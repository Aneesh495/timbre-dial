#pragma once
#include <array>
#include <span>
#include <complex>
#include "profile.hpp"
#include <vector>

namespace dial {


struct Meter {
    float pitch = 0;
    float confidence = 0;
    std::array<float, 64> bands{};
};

// One owner per channel. All FFT tables and scratch space exist before audio starts.
class Engine {
    using Bin = std::complex<float>;
    double rate;
    int size, hop, cursor = 0;
    std::vector<float> input, ring, output, window, phase, harmony, doublePhase, previous, magnitude, envelope, priorPower;
    std::vector<Bin> spectrum, shifted, roots;
    std::vector<int> order, peaks;
    std::vector<float> difference;
    Meter meter;
    float wet = 0, gate = 1, gain = 1, low = 0, last = 0;
    float previousEnergy = 0, robotPhase = 0;
    unsigned random = 12619;
    Controls active;
    bool first = true;
    void fft(std::vector<Bin>& data, bool inverse) const;
    void track();
    void transform(const Controls& controls, double advance);
    void addVoice(std::vector<float>& phases, float ratio, float amount, double advance);
    void grains(float ratio);
    float finish(float dry, float processed, const Controls& controls);
public:
    explicit Engine(double sampleRate);
    void reset();
    int latency() const { return size; }
    int step() const { return hop; }
    const Meter& meters() const { return meter; }
    std::span<float> analysis() { return input; }
    void frame(const Controls& controls, double advance);
    float emit(float dry, const Controls& controls);
    float process(float sample, const Controls& controls);
};
} // namespace dial
