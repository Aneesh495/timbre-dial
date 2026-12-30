#pragma once
#include <array>
#include <complex>
#include <span>
#include <vector>

namespace dial {
struct Controls {
    float pitch = 0;
    float formant = 0;
    float mix = 1;
    bool bypass = false;
};

struct Meter {
    float pitch = 0;
    float confidence = 0;
    std::array<float, 64> bands{};
};

// One owner per channel. All FFT tables and scratch space exist before audio starts.
class Engine {
    using Bin = std::complex<float>;
    int rate, size, hop, cursor = 0;
    std::vector<float> input, output, window, phase, previous, magnitude, envelope;
    std::vector<Bin> spectrum, shifted, roots;
    std::vector<int> order, peaks;
    std::vector<float> difference;
    Meter meter;
    float wet = 0;
    bool first = true;
    void fft(std::vector<Bin>& data, bool inverse) const;
    void track();
    void transform(const Controls& controls, double advance);
public:
    explicit Engine(int sampleRate);
    int latency() const { return size; }
    int step() const { return hop; }
    const Meter& meters() const { return meter; }
    float process(float sample, const Controls& controls);
};
} // namespace dial
