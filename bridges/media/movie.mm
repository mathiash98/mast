// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// movie.hpp by AVFoundation. It is loaded when a program first writes a film, so its functions and names are looked up.
#import <AVFoundation/AVFoundation.h>
#include <dlfcn.h>
#include <unistd.h>
#include <mutex>
#include <vector>
#include "movie.hpp"

namespace movie {
namespace {

#define FUNCTIONS(X) X(CMAudioFormatDescriptionCreate) X(CMBlockBufferCreateWithMemoryBlock) X(CMBlockBufferReplaceDataBytes) X(CMAudioSampleBufferCreateReadyWithPacketDescriptions) \
    X(CVPixelBufferPoolCreatePixelBuffer) X(CVPixelBufferLockBaseAddress) X(CVPixelBufferUnlockBaseAddress) X(CVPixelBufferGetBaseAddressOfPlane) X(CVPixelBufferGetBytesPerRowOfPlane) X(CVBufferSetAttachment)
#define NAMES(X) X(AVFileTypeMPEG4) X(AVMediaTypeVideo) X(AVMediaTypeAudio) X(AVVideoCodecKey) X(AVVideoCodecTypeH264) X(AVVideoCodecTypeHEVC) X(AVVideoWidthKey) X(AVVideoHeightKey) X(AVVideoCompressionPropertiesKey) \
    X(AVVideoAverageBitRateKey) X(AVVideoProfileLevelKey) X(AVVideoExpectedSourceFrameRateKey) X(AVVideoMaxKeyFrameIntervalKey) X(AVVideoAllowFrameReorderingKey) \
    X(AVVideoProfileLevelH264BaselineAutoLevel) X(AVVideoProfileLevelH264MainAutoLevel) X(AVVideoProfileLevelH264HighAutoLevel) X(AVVideoPixelAspectRatioKey) X(AVVideoPixelAspectRatioHorizontalSpacingKey) \
    X(AVVideoPixelAspectRatioVerticalSpacingKey) X(AVFormatIDKey) X(AVSampleRateKey) X(AVNumberOfChannelsKey) X(AVEncoderBitRateKey) X(AVChannelLayoutKey)
#define COLORS(X) X(kCVPixelBufferPixelFormatTypeKey) X(kCVPixelBufferWidthKey) X(kCVPixelBufferHeightKey) X(kCVPixelBufferIOSurfacePropertiesKey) X(kCVImageBufferYCbCrMatrixKey) X(kCVImageBufferYCbCrMatrix_ITU_R_709_2) \
    X(kCVImageBufferYCbCrMatrix_ITU_R_601_4) X(kCVImageBufferColorPrimariesKey) X(kCVImageBufferColorPrimaries_ITU_R_709_2) X(kCVImageBufferTransferFunctionKey) X(kCVImageBufferTransferFunction_ITU_R_709_2)
struct Library {
#define X(name) decltype(&::name) name = nullptr;
    FUNCTIONS(X)
#undef X
#define X(name) __strong NSString *name = nil;
    NAMES(X)
#undef X
#define X(name) CFStringRef name = nullptr;
    COLORS(X)
#undef X
    Class writer = Nil, input = Nil, adaptor = Nil;
    bool there = false;
};
const Library &the() {
    static const Library &all = *[] {
        auto *l = new Library;
        // AVFoundation brings CoreMedia and CoreVideo.
        if (!dlopen("/System/Library/Frameworks/AVFoundation.framework/AVFoundation", RTLD_LAZY | RTLD_GLOBAL)) return l;
        bool good = true;
        auto find = [&](const char *name) { void *p = dlsym(RTLD_DEFAULT, name); if (!p) good = false; return p; };
#define X(name) l->name = reinterpret_cast<decltype(l->name)>(find(#name));
        FUNCTIONS(X)
#undef X
#define X(name) if (void *p = find(#name)) l->name = *static_cast<NSString *__unsafe_unretained *>(p);
        NAMES(X)
#undef X
#define X(name) if (void *p = find(#name)) l->name = *static_cast<CFStringRef *>(p);
        COLORS(X)
#undef X
        l->writer = NSClassFromString(@"AVAssetWriter");
        l->input = NSClassFromString(@"AVAssetWriterInput");
        l->adaptor = NSClassFromString(@"AVAssetWriterInputPixelBufferAdaptor");
        l->there = good && l->writer && l->input && l->adaptor;
        return l;
    }();
    return all;
}
CMTime at(int64_t t) { return { t, 10000000, kCMTimeFlags_Valid, 0 }; }

class Writer final : public Movie {
    struct Track { AVAssetWriterInput *input; AVAssetWriterInputPixelBufferAdaptor *pictures; Sounds sounds; CMAudioFormatDescriptionRef form = nullptr; };
    AVAssetWriter *writer;
    std::vector<Track> tracks;
    std::mutex lock;
    bool begun = false, timed = false, over = false;
    // Both kinds may be written from threads of their own: the first time of either begins the film.
    void time(int64_t t) { std::lock_guard hold(lock); if (!timed) { timed = true; [writer startSessionAtSourceTime:at(t)]; } }
    // The encoder says when it has room.
    bool ready(AVAssetWriterInput *i) {
        for (int n = 0; !i.readyForMoreMediaData; n++) {
            if (writer.status != AVAssetWriterStatusWriting || n > 30000) return false;
            usleep(1000);
        }
        return writer.status == AVAssetWriterStatusWriting;
    }
    int add(AVMediaType kind, NSDictionary *how, Track t) {
        if (begun) return -1;
        // AVAssetWriterInput throws for settings that it can't have.
        @try {
            if (![writer canApplyOutputSettings:how forMediaType:kind]) return -1;
            t.input = [the().input assetWriterInputWithMediaType:kind outputSettings:how];
            // Without it a track is refused more until the others have as much, and a program may write one after the other.
            t.input.expectsMediaDataInRealTime = YES;
            if (!t.form) t.input.mediaTimeScale = 90000;                // or times would be in 600ths of a second
            if (![writer canAddInput:t.input]) return -1;
            [writer addInput:t.input];
        } @catch (NSException *) { return -1; }
        tracks.push_back(t);
        return static_cast<int>(tracks.size()) - 1;
    }
public:
    explicit Writer(AVAssetWriter *w) : writer(w) {}
    ~Writer() override {
        @autoreleasepool {
            if (begun && !over) @try { [writer cancelWriting]; } @catch (NSException *) {}
            for (auto &t : tracks) if (t.form) CFRelease(t.form);
        }
    }
    int add(const Pictures &p) override {
        @autoreleasepool {
            auto &l = the();
            NSMutableDictionary *more = [NSMutableDictionary dictionary];
            if (p.bits) more[l.AVVideoAverageBitRateKey] = @(p.bits);
            if (p.rate > 0) more[l.AVVideoExpectedSourceFrameRateKey] = @(p.rate);
            if (p.between_keys) more[l.AVVideoMaxKeyFrameIntervalKey] = @(p.between_keys);
            more[l.AVVideoAllowFrameReorderingKey] = @NO;
            if (!p.hevc) more[l.AVVideoProfileLevelKey] = p.profile == 100 ? l.AVVideoProfileLevelH264HighAutoLevel : p.profile == 77 ? l.AVVideoProfileLevelH264MainAutoLevel : l.AVVideoProfileLevelH264BaselineAutoLevel;
            NSMutableDictionary *how = [@{ l.AVVideoCodecKey: p.hevc ? l.AVVideoCodecTypeHEVC : l.AVVideoCodecTypeH264, l.AVVideoWidthKey: @(p.width), l.AVVideoHeightKey: @(p.height), l.AVVideoCompressionPropertiesKey: more } mutableCopy];
            if (p.shape_x != p.shape_y && p.shape_x && p.shape_y) how[l.AVVideoPixelAspectRatioKey] = @{ l.AVVideoPixelAspectRatioHorizontalSpacingKey: @(p.shape_x), l.AVVideoPixelAspectRatioVerticalSpacingKey: @(p.shape_y) };
            int n = add(l.AVMediaTypeVideo, how, Track{});
            if (n < 0) return n;
            auto &t = tracks[static_cast<size_t>(n)];
            t.pictures = [l.adaptor assetWriterInputPixelBufferAdaptorWithAssetWriterInput:t.input sourcePixelBufferAttributes:@{
                (__bridge NSString *)l.kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange), (__bridge NSString *)l.kCVPixelBufferWidthKey: @(p.width),
                (__bridge NSString *)l.kCVPixelBufferHeightKey: @(p.height), (__bridge NSString *)l.kCVPixelBufferIOSurfacePropertiesKey: @{} }];
            return n;
        }
    }
    int add(const Sounds &s) override {
        @autoreleasepool {
            auto &l = the();
            NSMutableDictionary *how = [@{ l.AVFormatIDKey: @(kAudioFormatMPEG4AAC), l.AVSampleRateKey: @(s.rate), l.AVNumberOfChannelsKey: @(s.channels) } mutableCopy];
            // Windows has the six in the order of WAVEFORMATEXTENSIBLE's mask: left, right, center, low, and two behind.
            AudioChannelLayout six{};
            six.mChannelLayoutTag = kAudioChannelLayoutTag_MPEG_5_1_A;
            if (s.channels == 6) how[l.AVChannelLayoutKey] = [NSData dataWithBytes:&six length:sizeof six];
            Track t{};
            t.sounds = s;
            AudioStreamBasicDescription d = { static_cast<double>(s.rate), kAudioFormatLinearPCM, kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked, 2 * s.channels, 1, 2 * s.channels, s.channels, 16, 0 };
            if (l.CMAudioFormatDescriptionCreate(nullptr, &d, s.channels == 6 ? sizeof six : 0, s.channels == 6 ? &six : nullptr, 0, nullptr, nullptr, &t.form)) return -1;
            // The Mac's encoder has a most for each rate and number of channels, below Windows' for one: then its own choice.
            int n = -1;
            if (s.bits) { NSMutableDictionary *wanted = [how mutableCopy]; wanted[l.AVEncoderBitRateKey] = @(s.bits); n = add(l.AVMediaTypeAudio, wanted, t); }
            if (n < 0) n = add(l.AVMediaTypeAudio, how, t);
            if (n < 0) CFRelease(t.form);
            return n;
        }
    }
    bool begin() override {
        @autoreleasepool {
            if (begun) return false;
            @try { begun = [writer startWriting]; } @catch (NSException *) {}
            return begun;
        }
    }
    bool picture(int track, int64_t when, bool large, const std::function<bool(uint8_t *const[2], const int[2])> &fill) override {
        @autoreleasepool {
            auto &l = the();
            auto &t = tracks[static_cast<size_t>(track)];
            time(when);
            CVPixelBufferRef b = nullptr;
            if (!ready(t.input) || !t.pictures.pixelBufferPool || l.CVPixelBufferPoolCreatePixelBuffer(nullptr, t.pictures.pixelBufferPool, &b) || !b) return false;
            l.CVPixelBufferLockBaseAddress(b, 0);
            uint8_t *planes[2] = { static_cast<uint8_t *>(l.CVPixelBufferGetBaseAddressOfPlane(b, 0)), static_cast<uint8_t *>(l.CVPixelBufferGetBaseAddressOfPlane(b, 1)) };
            int strides[2] = { static_cast<int>(l.CVPixelBufferGetBytesPerRowOfPlane(b, 0)), static_cast<int>(l.CVPixelBufferGetBytesPerRowOfPlane(b, 1)) };
            bool good = fill(planes, strides);
            l.CVPixelBufferUnlockBaseAddress(b, 0);
            l.CVBufferSetAttachment(b, l.kCVImageBufferYCbCrMatrixKey, large ? l.kCVImageBufferYCbCrMatrix_ITU_R_709_2 : l.kCVImageBufferYCbCrMatrix_ITU_R_601_4, kCVAttachmentMode_ShouldPropagate);
            l.CVBufferSetAttachment(b, l.kCVImageBufferColorPrimariesKey, l.kCVImageBufferColorPrimaries_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
            l.CVBufferSetAttachment(b, l.kCVImageBufferTransferFunctionKey, l.kCVImageBufferTransferFunction_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
            if (good) @try { good = [t.pictures appendPixelBuffer:b withPresentationTime:at(when)]; } @catch (NSException *) { good = false; }
            CFRelease(b);
            return good;
        }
    }
    bool sound(int track, int64_t when, const int16_t *samples, size_t frames) override {
        @autoreleasepool {
            auto &l = the();
            auto &t = tracks[static_cast<size_t>(track)];
            size_t size = 2 * frames * t.sounds.channels;
            if (!frames) return true;
            time(when);
            CMBlockBufferRef b = nullptr;
            CMSampleBufferRef s = nullptr;
            if (!ready(t.input) || l.CMBlockBufferCreateWithMemoryBlock(nullptr, nullptr, size, nullptr, nullptr, 0, size, kCMBlockBufferAssureMemoryNowFlag, &b) || !b) return false;
            bool good = !l.CMBlockBufferReplaceDataBytes(samples, b, 0, size) && !l.CMAudioSampleBufferCreateReadyWithPacketDescriptions(nullptr, b, t.form, static_cast<CMItemCount>(frames), at(when), nullptr, &s) && s;
            if (good) @try { good = [t.input appendSampleBuffer:s]; } @catch (NSException *) { good = false; }
            if (s) CFRelease(s);
            CFRelease(b);
            return good;
        }
    }
    bool finish(int64_t end) override {
        @autoreleasepool {
            if (!begun || over) return false;
            over = true;
            if (!timed) { [writer cancelWriting]; return false; }      // nothing was written
            for (auto &t : tracks) [t.input markAsFinished];
            // The last picture is as long as it says, not as the one before it.
            [writer endSessionAtSourceTime:at(end)];
            dispatch_semaphore_t done = dispatch_semaphore_create(0);
            [writer finishWritingWithCompletionHandler:^{ dispatch_semaphore_signal(done); }];
            dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
            return writer.status == AVAssetWriterStatusCompleted;
        }
    }
};

} // namespace

std::unique_ptr<Movie> Movie::make(const std::string &path) {
    @autoreleasepool {
        auto &l = the();
        if (!l.there) return nullptr;
        AVAssetWriter *w = [l.writer assetWriterWithURL:[NSURL fileURLWithPath:@(path.c_str())] fileType:l.AVFileTypeMPEG4 error:nil];
        return w ? std::make_unique<Writer>(w) : nullptr;
    }
}

} // namespace movie
