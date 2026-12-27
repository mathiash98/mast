// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// The sink writer: a film of what this makes itself, which the source reader reads again.
#include "program.hpp"

static const DWORD ALL = MF_SINK_WRITER_ALL_STREAMS;
static IMFMediaType *picture_kind(REFGUID sub, UINT w, UINT h) { IMFMediaType *t = type_of(MFMediaType_Video, sub); MFSetAttributeSize(t, MF_MT_FRAME_SIZE, w, h); MFSetAttributeRatio(t, MF_MT_FRAME_RATE, 30, 1); MFSetAttributeRatio(t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1); t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive); return t; }
static IMFMediaType *film_kind(REFGUID sub, UINT w, UINT h) { IMFMediaType *t = picture_kind(sub, w, h); t->SetUINT32(MF_MT_AVG_BITRATE, 2000000); return t; }
static IMFMediaType *sound_kind(REFGUID sub, UINT rate, UINT channels, UINT bits) { IMFMediaType *t = type_of(MFMediaType_Audio, sub); t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels); t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate); t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, bits); return t; }
static IMFMediaType *aac_kind(UINT rate, UINT channels) { IMFMediaType *t = sound_kind(MFAudioFormat_AAC, rate, channels, 16); t->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 20000); return t; }
static HRESULT write(IMFSinkWriter *w, DWORD stream, const void *data, size_t size, LONGLONG at, LONGLONG length) {
    IMFMediaBuffer *b = NULL; IMFSample *s = NULL; BYTE *p = NULL;
    TRY(MFCreateMemoryBuffer((DWORD)size, &b)); TRY(b->Lock(&p, NULL, NULL)); memcpy(p, data, size); b->Unlock(); b->SetCurrentLength((DWORD)size);
    TRY(MFCreateSample(&s)); s->AddBuffer(b); s->SetSampleTime(at); s->SetSampleDuration(length); HRESULT r = w->WriteSample(stream, s); s->Release(); b->Release(); return r;
}
// Red above, blue below, and a bar on the left that gets lighter with each picture.
static const int W = 320, H = 240;
static Color drawn(int n, int x, int y) { if (x < W / 4) { int v = 8 * n; return { v, v, v }; } return y < H / 2 ? Color{ 255, 0, 0 } : Color{ 0, 0, 255 }; }
static void check_film(const wchar_t *name, int pictures, double hz, UINT rate) {
    IMFSourceReader *r = NULL; TRY(MFCreateSourceReaderFromURL(name, NULL, &r)); if (!r) return;
    const DWORD VIDEO = MF_SOURCE_READER_FIRST_VIDEO_STREAM, SOUND = MF_SOURCE_READER_FIRST_AUDIO_STREAM; DWORD stream, flags = 0; LONGLONG at; IMFSample *s; int n = 0, wrong = 0;
    IMFMediaType *t = NULL; GUID g; OK(r->GetNativeMediaType(VIDEO, 0, &t)); OK(t->GetGUID(MF_MT_SUBTYPE, &g)); CHECK(g == MFVideoFormat_H264); t->Release();
    PROPVARIANT v; OK(r->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v)); NEAR((double)v.uhVal.QuadPart / SECOND, pictures / 30.0, 0.05);
    t = type_of(MFMediaType_Video, MFVideoFormat_NV12); OK(r->SetCurrentMediaType(VIDEO, NULL, t)); t->Release();
    for (; !(flags & MF_SOURCE_READERF_ENDOFSTREAM) && n < 1000;) {
        OK(r->ReadSample(VIDEO, 0, &stream, &flags, &at, &s)); if (!s) continue;
        IMFMediaBuffer *b = NULL; BYTE *p; OK(s->ConvertToContiguousBuffer(&b)); OK(b->Lock(&p, NULL, NULL));
        bool good = fabs(at * 30.0 / SECOND - n) < 0.05;
        for (int y : { 40, 200 }) for (int x : { 30, 240 }) { Color c = nv12_at(p, W, H, x, y), d = drawn(n, x, y); if (!is_color(c, d.r, d.g, d.b, 16)) { good = false; if (!wrong) printf("  picture %d at %d,%d: %d,%d,%d\n", n, x, y, c.r, c.g, c.b); } }
        wrong += !good; n++; b->Unlock(); b->Release(); s->Release();
    }
    IS(n, pictures); IS(wrong, 0);
    if (hz) {
        t = sound_kind(MFAudioFormat_Float, rate, 2, 32); OK(r->SetCurrentMediaType(SOUND, NULL, t)); t->Release(); v.vt = VT_I8; v.hVal.QuadPart = 0; OK(r->SetCurrentPosition(GUID_NULL, v));
        std::vector<float> all; flags = 0; double first = -1;
        while (!(flags & MF_SOURCE_READERF_ENDOFSTREAM)) { OK(r->ReadSample(SOUND, 0, &stream, &flags, &at, &s)); if (!s) continue; if (first < 0) first = (double)at / SECOND; IMFMediaBuffer *b; BYTE *p; DWORD k; OK(s->ConvertToContiguousBuffer(&b)); OK(b->Lock(&p, NULL, &k)); all.insert(all.end(), (float *)p, (float *)(p + k)); b->Unlock(); b->Release(); s->Release(); }
        NEAR(all.size() / 2.0 / rate, pictures / 30.0, 0.1); NEAR(first, 0, 0.05);
        if (all.size() > rate) { size_t from = all.size() / 4 & ~(size_t)1; NEAR(strength(&all[from], all.size() / 4, 2, 0, rate, hz), 0.5, 0.05); NEAR(strength(&all[from], all.size() / 4, 2, 1, rate, hz), 0.25, 0.05); NEAR(strength(&all[from], all.size() / 4, 2, 0, rate, hz * 1.3), 0, 0.02); }
    }
    r->Release();
}
struct Told : Own<IMFSinkWriterCallback, &IID_IMFSinkWriterCallback> {
    HANDLE done = CreateEventW(NULL, FALSE, FALSE, NULL); HRESULT status = 1; void *marked = NULL; DWORD stream = 99; bool in_turn = false;
    STDMETHODIMP OnFinalize(HRESULT r) override { status = r; in_turn = marked != NULL; SetEvent(done); return S_OK; }
    STDMETHODIMP OnMarker(DWORD s, LPVOID c) override { stream = s; marked = c; return S_OK; }
};
void write_part() {
    const LONGLONG each = SECOND / 30; const int count = 30; DWORD video = 9, sound = 9; IMFSinkWriter *w = NULL; IMFMediaType *t;
    IS(MFCreateSinkWriterFromURL(NULL, NULL, NULL, &w), E_INVALIDARG); CHECK(FAILED(MFCreateSinkWriterFromURL(L"film.wmv", NULL, NULL, &w))); CHECK(!w); CHECK(FAILED(MFCreateSinkWriterFromURL(L"no\\such\\film.mp4", NULL, NULL, &w))); CHECK(GetFileAttributesW(L"film.wmv") == INVALID_FILE_ATTRIBUTES);
    // Pictures with the last line first, as RGB is without a word on it, and sound that has another rate and form than the file.
    OK(MFCreateSinkWriterFromURL(L"written.mp4", NULL, NULL, &w)); IS(w->BeginWriting(), MF_E_INVALIDREQUEST);
    t = film_kind(MFVideoFormat_WMV3, W, H); IS(w->AddStream(t, &video), MF_E_INVALIDMEDIATYPE); t->Release(); t = film_kind(MFVideoFormat_H264, W, H); OK(w->AddStream(t, &video)); IS(video, 0); t->Release();
    t = aac_kind(22050, 2); IS(w->AddStream(t, &sound), MF_E_INVALIDMEDIATYPE); t->Release(); t = aac_kind(44100, 2); OK(w->AddStream(t, &sound)); IS(sound, 1); t->Release();
    t = picture_kind(MFVideoFormat_RGB32, W, H); IS(w->SetInputMediaType(7, t, NULL), MF_E_INVALIDSTREAMNUMBER); IS(w->SetInputMediaType(sound, t, NULL), MF_E_INVALIDMEDIATYPE); OK(w->SetInputMediaType(video, t, NULL)); t->Release(); IS(w->BeginWriting(), MF_E_INVALIDREQUEST);
    t = sound_kind(MFAudioFormat_Float, 48000, 2, 32); OK(w->SetInputMediaType(sound, t, NULL)); t->Release();
    std::vector<BYTE> rgb(W * H * 4); std::vector<float> pcm(1600 * 2); IS(write(w, video, rgb.data(), rgb.size(), 0, each), MF_E_INVALIDREQUEST); IS(w->Finalize(), MF_E_INVALIDREQUEST); OK(w->BeginWriting()); IS(w->BeginWriting(), MF_E_INVALIDREQUEST); IS(w->PlaceMarker(video, NULL), MF_E_INVALIDREQUEST); IS(write(w, 5, rgb.data(), rgb.size(), 0, each), MF_E_INVALIDSTREAMNUMBER);
    for (int n = 0; n < count; n++) {
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { Color c = drawn(n, x, y); BYTE *p = &rgb[(H - 1 - y) * W * 4 + x * 4]; p[0] = (BYTE)c.b; p[1] = (BYTE)c.g; p[2] = (BYTE)c.r; }
        // The times begin at five seconds: the film doesn't.
        OK(write(w, video, rgb.data(), rgb.size(), 5 * SECOND + n * each, each));
        for (int i = 0; i < 1600; i++) { double v = sin(2 * 3.14159265358979 * 1000 * (n * 1600 + i) / 48000); pcm[2 * i] = (float)(0.5 * v); pcm[2 * i + 1] = (float)(0.25 * v); }
        OK(write(w, sound, pcm.data(), pcm.size() * 4, 5 * SECOND + n * each, each));
    }
    MF_SINK_WRITER_STATISTICS a = {}; IS(w->GetStatistics(video, &a), E_INVALIDARG); a.cb = sizeof a; OK(w->GetStatistics(video, &a)); IS(a.qwNumSamplesReceived, count); CHECK(a.llLastTimestampReceived == 5 * SECOND + (count - 1) * each); a.cb = sizeof a; OK(w->GetStatistics(ALL, &a)); IS(a.qwNumSamplesReceived, 2 * count);
    OK(w->NotifyEndOfSegment(ALL)); OK(w->Finalize()); IS(write(w, video, rgb.data(), rgb.size(), 9 * SECOND, each), MF_E_INVALIDREQUEST); IS(w->Release(), 0);
    check_film(L"written.mp4", count, 1000, 44100);
    // NV12 of another size into a byte stream, one kind after the other, and with a callback.
    IMFAttributes *how; IMFByteStream *to; Told told; OK(MFCreateAttributes(&how, 2)); OK(how->SetUnknown(MF_SINK_WRITER_ASYNC_CALLBACK, &told)); OK(MFCreateFile(MF_ACCESSMODE_READWRITE, MF_OPENMODE_DELETE_IF_EXIST, MF_FILEFLAGS_NONE, L"streamed.mp4", &to)); w = NULL;
    OK(how->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4)); OK(MFCreateSinkWriterFromURL(NULL, to, how, &w)); t = film_kind(MFVideoFormat_H264, W, H); OK(w->AddStream(t, &video)); t->Release(); t = aac_kind(48000, 2); OK(w->AddStream(t, &sound)); t->Release();
    t = picture_kind(MFVideoFormat_NV12, 2 * W, 2 * H); OK(w->SetInputMediaType(video, t, NULL)); t->Release(); t = sound_kind(MFAudioFormat_PCM, 48000, 2, 16); OK(w->SetInputMediaType(sound, t, NULL)); t->Release(); OK(w->BeginWriting());
    const int many = 90; std::vector<BYTE> nv(4 * W * H * 3 / 2); std::vector<short> s16(1600 * 2);
    for (int n = 0; n < many; n++) {
        for (int y = 0; y < 2 * H; y++) for (int x = 0; x < 2 * W; x++) { Color c = drawn(n % 30, x / 2, y / 2); double l = 0.299 * c.r + 0.587 * c.g + 0.114 * c.b; nv[y * 2 * W + x] = (BYTE)lrint(16 + l * 219 / 255); BYTE *q = &nv[4 * W * H + (y / 2) * 2 * W + (x & ~1)]; q[0] = (BYTE)lrint(128 + (c.b - l) / 1.772 * 224 / 255); q[1] = (BYTE)lrint(128 + (c.r - l) / 1.402 * 224 / 255); }
        OK(write(w, video, nv.data(), nv.size(), n * each, each));
    }
    for (int n = 0; n < many; n++) { for (int i = 0; i < 1600; i++) { double v = sin(2 * 3.14159265358979 * 1000 * (n * 1600 + i) / 48000); s16[2 * i] = (short)lrint(16383 * v); s16[2 * i + 1] = (short)lrint(8191 * v); } OK(write(w, sound, s16.data(), s16.size() * 2, n * each, each)); }
    OK(w->PlaceMarker(sound, &told)); OK(w->Finalize()); IS(WaitForSingleObject(told.done, 20000), WAIT_OBJECT_0); IS(told.status, S_OK); CHECK(told.marked == &told && told.stream == sound && told.in_turn); IS(w->Release(), 0); to->Close(); to->Release(); how->Release(); IS(told.count, 1);
    IMFSourceReader *r = NULL; OK(MFCreateSourceReaderFromURL(L"streamed.mp4", NULL, &r)); PROPVARIANT v; OK(r->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v)); NEAR((double)v.uhVal.QuadPart / SECOND, 3, 0.05); r->Release();
    CHECK(FAILED(MFCreateSinkWriterFromURL(NULL, NULL, NULL, &w)));
}
