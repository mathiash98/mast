// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// mfreadwrite.dll's sink writer, from Microsoft's documentation of mfreadwrite.h, "Sink Writer", "MPEG-4 File Sink", "H.264
// Video Encoder" and "AAC Encoder". It writes MP4 files with H.264, HEVC and AAC, encoded by the Mac, see movie.hpp.
// Partial: other files and encoders fail as on a Windows without them; what is compressed already isn't taken as it is; the
// encoders have no interfaces of their own, and of SetInputMediaType's settings for them nothing is read.
#include "media.hpp"
#include "movie.hpp"
#include <algorithm>
#include <cmath>
#include <unistd.h>

using media::Time;

constexpr DWORD ALL_STREAMS = 0xFFFFFFFE, THE_SINK = 0xFFFFFFFF;

class Writer final : public Object<IMFSinkWriter> {
    struct Lane {
        std::mutex lock;                        // of a stream's samples, that two threads may write two streams
        bool video = false;
        movie::Pictures pictures;
        movie::Sounds sounds;
        int track = -1;                         // of the film's, once the input is known
        // What the program gives.
        const PixelKind *kind = nullptr;
        int width = 0, height = 0, stride = 0, space = 0;
        audio::Format format;
        media::Scaler scaler;
        std::unique_ptr<media::Resampler> resampler;
        std::vector<uint8_t> bytes, converted;
        Time last = media::NO_TIME, base = media::NO_TIME;
        uint64_t frames = 0;                    // of sound since `base`
        SinkWriterStatistics so_far{};
    };
    std::mutex lock;                            // of what follows; a lane's is taken after it, never before
    enum { SETTING_UP, WRITING, ENDED } state = SETTING_UP;
    std::vector<std::unique_ptr<Lane>> lanes;
    Time end = media::NO_TIME;
    std::unique_ptr<movie::Movie> film;
    std::string path;                           // of the file on the Mac,
    std::shared_ptr<media::Bytes> to;           // which goes here in the end if the program gave a stream
    Ref<IMFSinkWriterCallback> callback;
    Worker worker;

    // The stream, if there is one, while the writer is at work.
    HRESULT find(DWORD stream, Lane *&lane, bool all = false) {
        std::lock_guard hold(lock);
        lane = nullptr;
        if (state != WRITING) return MF_E_INVALIDREQUEST;
        if (stream < lanes.size()) lane = lanes[stream].get();
        return lane || (all && stream == ALL_STREAMS) ? S_OK : MF_E_INVALIDSTREAMNUMBER;
    }
    bool write_picture(Lane &l, IMFSample *sample, Time time) {
        // A picture in a buffer that knows its lines goes by them, and is never upside down. Another is as the type says.
        DWORD count = 0;
        Ref<IMFMediaBuffer> one;
        IMFMediaBuffer *b = nullptr;
        if (!failed(sample->GetBufferCount({ &count })) && count == 1 && !failed(sample->GetBufferByIndex(0, &b))) one = Ref<IMFMediaBuffer>(b);
        auto lines = query<IMF2DBuffer>(one);
        media::Picture is = { l.kind->format, l.kind->swapped, l.width, l.height, std::abs(l.stride) };
        BYTE *at = nullptr;
        LONG stride = 0;
        if (!lines || failed(lines->Lock2D({ &at }, { &stride })) || !at) {
            lines = {};
            if (!read_sample(sample, l.bytes) || l.bytes.size() < is.size()) return false;
            at = l.bytes.data();
            stride = l.stride;
        } else if (stride < 0) at += static_cast<ptrdiff_t>(stride) * (l.height - 1);       // from the first line to where the memory begins
        auto frame = media::frame_of(is, at, static_cast<int>(stride));
        bool large = l.space ? l.space == 1 : l.height > 576;
        frame->colorspace = large ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
        media::Picture wanted = { AV_PIX_FMT_NV12, false, l.pictures.width, l.pictures.height, (l.pictures.width + 1) & ~1 };
        bool good = film->picture(l.track, time, large, [&](uint8_t *const planes[2], const int strides[2]) {
            const uint8_t *from[2] = { frame->data[0], frame->data[1] };
            int pitch[2] = { frame->linesize[0], frame->linesize[1] };
            if (is.format != wanted.format || is.width != wanted.width || is.height != wanted.height) {
                l.converted.resize(wanted.size());
                if (!l.scaler.convert(frame.get(), wanted, l.converted.data(), wanted.stride)) return false;
                from[0] = l.converted.data();
                from[1] = from[0] + static_cast<ptrdiff_t>(wanted.stride) * wanted.height;
                pitch[0] = pitch[1] = wanted.stride;
            }
            for (int i = 0; i < 2; i++) for (int y = 0; y < (i ? (wanted.height + 1) / 2 : wanted.height); y++) memcpy(planes[i] + static_cast<ptrdiff_t>(y) * strides[i], from[i] + static_cast<ptrdiff_t>(y) * pitch[i], static_cast<size_t>(i ? wanted.stride : wanted.width));
            return true;
        });
        if (lines) lines->Unlock2D();
        return good;
    }
    // Sound goes on where the last sample ended, unless the program's time is ahead of that by more than it can be by rounding.
    bool write_sound(Lane &l, IMFSample *sample, Time time) {
        if (!read_sample(sample, l.bytes)) return false;
        Time now = l.base == media::NO_TIME ? media::NO_TIME : l.base + static_cast<Time>(l.frames * media::SECOND / l.sounds.rate);
        if (now == media::NO_TIME || time > now + media::SECOND / 50) {
            if (!finish_sound(l)) return false;
            l.base = time;
            l.frames = 0;
        }
        size_t frames = l.bytes.size() / l.format.frame();
        if (!l.resampler) return put(l, l.bytes.data(), frames);
        l.converted.clear();
        return !frames || (l.resampler->convert(media::sound_frame(l.format, l.bytes.data(), frames).get(), l.converted) && put(l, l.converted.data(), l.converted.size() / (2 * l.sounds.channels)));
    }
    bool put(Lane &l, const uint8_t *samples, size_t frames) {
        Time at = l.base + static_cast<Time>(l.frames * media::SECOND / l.sounds.rate);
        l.frames += frames;
        return film->sound(l.track, at, reinterpret_cast<const int16_t *>(samples), frames);
    }
    // What the resampler still has.
    bool finish_sound(Lane &l) {
        if (!l.resampler || l.base == media::NO_TIME) return true;
        l.converted.clear();
        if (l.resampler->convert(nullptr, l.converted) && !l.converted.empty() && !put(l, l.converted.data(), l.converted.size() / (2 * l.sounds.channels))) return false;
        l.resampler->reset();
        return true;
    }
    HRESULT finish() {
        for (auto &l : lanes) { std::lock_guard hold(l->lock); if (!l->video) finish_sound(*l); }
        bool good = film->finish(end);
        if (!to) return good ? S_OK : E_FAIL;
        auto made = good ? media::file_bytes(path) : nullptr;
        std::vector<uint8_t> part(1 << 20);
        for (int64_t at = 0; made && good;) {
            int n = made->read(at, part.data(), static_cast<int>(part.size()));
            if (n <= 0) { good = !n; break; }
            for (int done = 0; done < n;) {
                int w = to->write(at + done, part.data() + done, n - done);
                if (w <= 0) { good = false; break; }
                done += w;
            }
            at += n;
        }
        return good && made ? S_OK : E_FAIL;
    }
public:
    Writer(std::unique_ptr<movie::Movie> film, std::string path, std::shared_ptr<media::Bytes> to, IMFAttributes *a) : film(std::move(film)), path(std::move(path)), to(std::move(to)) {
        if (a) callback = get_object<IMFSinkWriterCallback>(a, MF_SINK_WRITER_ASYNC_CALLBACK);
    }
    ~Writer() override { film.reset(); if (to) ::unlink(path.c_str()); }

    HRESULT AddStream(IMFMediaType *type, DWORD *index) override {
        if (!type || !index) return E_POINTER;
        *index = THE_SINK;
        std::lock_guard hold(lock);
        if (state != SETTING_UP) return MF_E_INVALIDREQUEST;
        auto l = std::make_unique<Lane>();
        GUID major = get_guid(type, MF_MT_MAJOR_TYPE), sub = get_guid(type, MF_MT_SUBTYPE);
        l->video = major == MFMediaType_Video;
        if (l->video) {
            AVCodecID codec = codec_of(sub, false);
            uint64_t size = get_u64(type, MF_MT_FRAME_SIZE), rate = get_u64(type, MF_MT_FRAME_RATE), shape = get_u64(type, MF_MT_PIXEL_ASPECT_RATIO, two(1, 1));
            if ((codec != AV_CODEC_ID_H264 && codec != AV_CODEC_ID_HEVC) || !(size >> 32) || !(size & 0xFFFFFFFF) || size >> 32 > 16384 || (size & 0xFFFFFFFF) > 16384) return MF_E_INVALIDMEDIATYPE;
            l->pictures = { codec == AV_CODEC_ID_HEVC, static_cast<int>(size >> 32), static_cast<int>(size & 0xFFFFFFFF), rate & 0xFFFFFFFF ? static_cast<double>(rate >> 32) / static_cast<double>(rate & 0xFFFFFFFF) : 0,
                get_u32(type, MF_MT_AVG_BITRATE), get_u32(type, MF_MT_MPEG2_PROFILE), get_u32(type, MF_MT_MAX_KEYFRAME_SPACING), static_cast<uint32_t>(shape >> 32), static_cast<uint32_t>(shape) };
        } else {
            // As the encoder's page has them, with its usual rate.
            l->sounds = { get_u32(type, MF_MT_AUDIO_SAMPLES_PER_SECOND), get_u32(type, MF_MT_AUDIO_NUM_CHANNELS), 0 };
            auto &s = l->sounds;
            if (!(major == MFMediaType_Audio) || !(sub == MFAudioFormat_AAC) || (s.rate != 44100 && s.rate != 48000) || (s.channels != 1 && s.channels != 2 && s.channels != 6) || get_u32(type, MF_MT_AUDIO_BITS_PER_SAMPLE, 16) != 16) return MF_E_INVALIDMEDIATYPE;
            s.bits = 8 * get_u32(type, MF_MT_AUDIO_AVG_BYTES_PER_SECOND, s.channels == 6 ? 72000 : 12000);
        }
        *index = static_cast<DWORD>(lanes.size());
        lanes.push_back(std::move(l));
        return S_OK;
    }
    HRESULT SetInputMediaType(DWORD stream, IMFMediaType *type, IMFAttributes *) override {
        if (!type) return E_POINTER;
        std::lock_guard hold(lock);
        if (stream >= lanes.size()) return MF_E_INVALIDSTREAMNUMBER;
        if (state == ENDED) return MF_E_INVALIDREQUEST;
        auto &l = *lanes[stream];
        std::lock_guard busy(l.lock);
        if (!(get_guid(type, MF_MT_MAJOR_TYPE) == (l.video ? MFMediaType_Video : MFMediaType_Audio))) return MF_E_INVALIDMEDIATYPE;
        if (l.video) {
            const PixelKind *kind = nullptr;
            int width = l.pictures.width, height = l.pictures.height, stride = 0;
            if (!read_picture(type, kind, width, height, stride) || width <= 0 || height <= 0 || std::abs(stride) < least_stride(*kind, width)) return MF_E_INVALIDMEDIATYPE;
            // RGB in memory has its last line first if the type doesn't say how it is.
            UINT said = 0;
            if (kind->rgb && failed(type->GetUINT32(MF_MT_DEFAULT_STRIDE, { &said }))) stride = -stride;
            l.kind = kind;
            l.width = width;
            l.height = height;
            l.stride = stride;
            l.space = static_cast<int>(get_u32(type, MF_MT_YUV_MATRIX));
            if (l.track < 0) l.track = film->add(l.pictures);
        } else {
            audio::Format f = { audio::Sample::s16, l.sounds.channels, l.sounds.rate, 0 };
            if (!read_sound(type, f)) return MF_E_INVALIDMEDIATYPE;
            if (l.track >= 0 && !finish_sound(l)) return E_FAIL;
            l.base = media::NO_TIME;
            l.format = f;
            audio::Format wanted = { audio::Sample::s16, l.sounds.channels, l.sounds.rate, audio::default_mask(l.sounds.channels) };
            l.resampler = f.sample == wanted.sample && f.channels == wanted.channels && f.rate == wanted.rate ? nullptr : std::make_unique<media::Resampler>(wanted);
            if (l.track < 0) l.track = film->add(l.sounds);
        }
        return l.track < 0 ? MF_E_TOPO_CODEC_NOT_FOUND : S_OK;
    }
    HRESULT BeginWriting() override {
        std::lock_guard hold(lock);
        if (state != SETTING_UP || lanes.empty() || std::any_of(lanes.begin(), lanes.end(), [](auto &l) { return l->track < 0; })) return MF_E_INVALIDREQUEST;
        if (!film->begin()) return E_ACCESSDENIED;
        state = WRITING;
        return S_OK;
    }
    HRESULT WriteSample(DWORD stream, IMFSample *sample) override {
        if (!sample) return E_POINTER;
        Lane *l;
        if (HRESULT r = find(stream, l); failed(r)) return r;
        Time time = 0, length = 0;
        if (failed(sample->GetSampleTime({ &time }))) return MF_E_NO_SAMPLE_TIMESTAMP;
        sample->GetSampleDuration({ &length });
        { std::lock_guard hold(lock); end = std::max(end, time + std::max<Time>(length, 1)); }
        std::lock_guard busy(l->lock);
        auto &n = l->so_far;
        n.received++;
        n.last_received = time;
        // A picture whose time isn't after the last one's is dropped, as the page of the file sink has it.
        if (l->video && l->last != media::NO_TIME && time <= l->last) return S_OK;
        if (!(l->video ? write_picture(*l, sample, time) : write_sound(*l, sample, time))) return E_FAIL;
        l->last = n.last_encoded = n.last_processed = time;
        n.encoded++;
        n.processed++;
        return S_OK;
    }
    HRESULT SendStreamTick(DWORD stream, int64_t time) override {
        Lane *l;
        if (HRESULT r = find(stream, l); failed(r)) return r;
        std::lock_guard busy(l->lock);
        l->so_far.ticks++;
        l->so_far.last_tick = time;
        return S_OK;
    }
    // Samples are with the encoder as WriteSample returns, so a marker has nothing to wait for but its turn.
    HRESULT PlaceMarker(DWORD stream, void *context) override {
        Lane *l;
        if (HRESULT r = find(stream, l); failed(r)) return r;
        if (!callback) return MF_E_INVALIDREQUEST;
        worker.post([c = callback, stream, context] { c->OnMarker(stream, context); });
        return S_OK;
    }
    HRESULT NotifyEndOfSegment(DWORD stream) override { Lane *l; return find(stream, l, true); }
    HRESULT Flush(DWORD stream) override { Lane *l; return find(stream, l, true); }
    HRESULT Finalize() override {
        {
            std::lock_guard hold(lock);
            if (state != WRITING) return MF_E_INVALIDREQUEST;
            state = ENDED;
        }
        if (!callback) return finish();
        auto me = Ref<Writer>::share(this);
        worker.post([me] { me->callback->OnFinalize(me->finish()); });
        return S_OK;
    }
    HRESULT GetServiceForStream(DWORD stream, const GUID &, const GUID &, mbi::any out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        std::lock_guard hold(lock);
        return stream != THE_SINK && stream >= lanes.size() ? MF_E_INVALIDSTREAMNUMBER : MF_E_UNSUPPORTED_SERVICE;
    }
    HRESULT GetStatistics(DWORD stream, SinkWriterStatistics *out) override {
        if (!out) return E_POINTER;
        if (out->size != sizeof *out) return E_INVALIDARG;
        std::lock_guard hold(lock);
        if (stream != ALL_STREAMS && stream >= lanes.size()) return MF_E_INVALIDSTREAMNUMBER;
        SinkWriterStatistics all{};
        for (size_t i = 0; i < lanes.size(); i++) {
            if (stream != ALL_STREAMS && stream != i) continue;
            std::lock_guard busy(lanes[i]->lock);
            auto &n = lanes[i]->so_far;
            all.last_received = std::max(all.last_received, n.last_received);
            all.last_encoded = std::max(all.last_encoded, n.last_encoded);
            all.last_processed = std::max(all.last_processed, n.last_processed);
            all.last_tick = std::max(all.last_tick, n.last_tick);
            all.received += n.received;
            all.encoded += n.encoded;
            all.processed += n.processed;
            all.ticks += n.ticks;
        }
        all.size = sizeof all;
        *out = all;
        return S_OK;
    }
};

HRESULT make_writer(mbi::wide url, IMFByteStream *stream, IMFAttributes *a, IMFSinkWriter **out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    GUID kind = a ? get_guid(a, MF_TRANSCODE_CONTAINERTYPE) : GUID_NULL;
    if (!url && (!stream || kind == GUID_NULL)) return E_INVALIDARG;
    if (kind == GUID_NULL) {
        std::string name = narrow(url);
        size_t dot = name.rfind('.');
        std::string last = dot == std::string::npos ? "" : name.substr(dot);
        for (auto &c : last) c = static_cast<char>(tolower(c));
        if (last == ".mp4" || last == ".m4v" || last == ".m4a") kind = MFTranscodeContainerType_MPEG4;
    }
    if (!(kind == MFTranscodeContainerType_MPEG4)) return MF_E_NOT_FOUND;
    if (!ff::open()) return E_FAIL;
    std::string path;
    if (stream) {
        const char *folder = getenv("TMPDIR");
        path = std::string(folder && *folder ? folder : "/tmp") + "/mast-film.XXXXXX";
        int f = mkstemp(path.data());
        if (f < 0) return E_ACCESSDENIED;
        close(f);
    } else {
        std::u16string at = path_of(url);
        path = at.empty() ? "" : mac_path_of(at);
        // Whether there can be such a file is known now rather than with the first picture.
        if (path.empty() || !media::file_bytes(path, O_RDWR | O_CREAT | O_TRUNC)) return path.empty() ? MF_E_NOT_FOUND : errno == ENOENT ? hr(0x80070003) : E_ACCESSDENIED;
    }
    ::unlink(path.c_str());
    auto film = movie::Movie::make(path);
    if (!film) return E_FAIL;
    *out = new Writer(std::move(film), std::move(path), stream ? bytes_of(stream) : nullptr, a);
    return S_OK;
}
static HRESULT MFCreateSinkWriterFromURL(mbi::wide url, IMFByteStream *stream, IMFAttributes *a, IMFSinkWriter **out) { return make_writer(url, stream, a, out); }
// Partial: it writes only what the Mac's own writer does, not into a sink of the program's.
static HRESULT MFCreateSinkWriterFromMediaSink(IUnknown *, IMFAttributes *, mbi::any out) { if (!out) return E_POINTER; *out = nullptr; return E_NOTIMPL; }
extern const std::vector<mbi_export> writer_exports = { MBI_EXPORT(MFCreateSinkWriterFromURL, MFCreateSinkWriterFromURL), MBI_EXPORT(MFCreateSinkWriterFromMediaSink, MFCreateSinkWriterFromMediaSink) };
