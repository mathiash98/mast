// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// MP4 files that the Mac writes, by AVAssetWriter with VideoToolbox's and AudioToolbox's encoders. Times are in units of
// 100 ns; the first that comes is the film's beginning.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace movie {

struct Pictures { bool hevc = false; int width = 0, height = 0; double rate = 0; uint32_t bits = 0, profile = 0, between_keys = 0, shape_x = 1, shape_y = 1; };
struct Sounds { uint32_t rate = 0, channels = 0, bits = 0; };

class Movie {
public:
    // A new file at a path of the Mac's. NULL if it can't be one.
    static std::unique_ptr<Movie> make(const std::string &path);
    virtual ~Movie() = default;
    // The new track's number, or -1 for what the encoders don't take.
    virtual int add(const Pictures &p) = 0;
    virtual int add(const Sounds &s) = 0;
    virtual bool begin() = 0;
    // `fill` is given an NV12 picture to draw: its planes and their strides. `large`: its colors are BT.709's, else BT.601's.
    virtual bool picture(int track, int64_t time, bool large, const std::function<bool(uint8_t *const planes[2], const int strides[2])> &fill) = 0;
    // Samples of 16 bits, the channels one after another.
    virtual bool sound(int track, int64_t time, const int16_t *samples, size_t frames) = 0;
    // Waits until the file is whole. `end` is when its last picture and sound have ended.
    virtual bool finish(int64_t end) = 0;
};

} // namespace movie
