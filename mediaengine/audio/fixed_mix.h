#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ce::audio {
// One accumulator per capture source. No shared gain, envelope or audio history.
struct SourceMeter {
    double energy = 0;
    float peak = 0;
    uint64_t samples = 0, realFrames = 0;

    void Add(float* mix, const float* input, size_t count, size_t real, int percent) {
        const float gain = percent / 100.f;
        double sum = 0;
        float high = peak;
        for (size_t i=0; i<count; ++i) {
            const float x = input[i];
            sum += double(x)*x;
            high = (std::max)(high, std::abs(x));
            mix[i] += x * gain;
        }
        peak = high;
        energy += sum;
        samples += count;
        realFrames += real;
    }
    static double Db(double x) { return 20 * std::log10((std::max)(1.e-6, x)); }
    double Rms() const { return samples ? std::sqrt(energy/samples) : 0; }
};

// Protect only the final sum. Never scale neighboring frames or quiet passages.
inline void ClipOutput(float* data, size_t count) {
    for (size_t i=0; i<count; ++i) data[i]=std::clamp(data[i],-1.f,1.f);
}
}
