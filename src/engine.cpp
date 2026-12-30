#include "engine.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace dial {
namespace {
constexpr float tau = 2 * std::numbers::pi_v<float>;
int windowSize(int rate) {
    if (rate < 8000 || rate > 96000) throw std::invalid_argument("rate must be 8000 to 96000 Hz");
    return rate <= 24000 ? 512 : rate <= 48000 ? 1024 : 2048;
}
}

Engine::Engine(int sampleRate)
    : rate(sampleRate), size(windowSize(rate)), hop(size / 4),
      input(size), output(size), window(size), phase(size), previous(size),
      magnitude(size), envelope(size), spectrum(size), shifted(size), roots(size / 2),
      order(size), peaks(size), difference(size) {
    for (int i = 0; i < size; ++i) {
        window[i] = std::sin(tau * i / (2 * size));
        order[i] = (order[i / 2] >> 1) | ((i & 1) * (size / 2));
        if (i < size / 2) roots[i] = std::polar(1.f, -tau * i / size);
    }
}

void Engine::fft(std::vector<Bin>& data, bool inverse) const {
    for (int i = 0; i < size; ++i)
        if (i < order[i]) std::swap(data[i], data[order[i]]);
    for (int width = 2; width <= size; width *= 2) {
        for (int base = 0; base < size; base += width) {
            for (int j = 0; j < width / 2; ++j) {
                Bin w = roots[j * size / width];
                Bin& a = data[base + j];
                Bin& b = data[base + j + width / 2];
                const Bin product = b * (inverse ? std::conj(w) : w);
                b = a - product;
                a += product;
            }
        }
    }
    if (inverse) for (auto& bin : data) bin /= size;
}

// Decimated YIN difference on a fixed comparison interval. An unvoiced
// estimate has no frequency, even if a noisy lag happens to be the minimum.
void Engine::track() {
    const int stride = std::max(1, rate / 12000);
    const int limit = std::min(size / (2 * stride), rate / (75 * stride));
    const int low = std::max(2, rate / (650 * stride));
    float sum = 0;
    meter.pitch = meter.confidence = 0;
    for (int lag = 1; lag <= limit; ++lag) {
        float error = 0;
        for (int i = 0; i < size / 2; i += stride) {
            const float delta = input[i] - input[i + lag * stride];
            error += delta * delta;
        }
        sum += error;
        difference[lag] = sum > 1e-7f ? error * lag / sum : 1;
        if (lag > low && difference[lag - 1] < .22f && difference[lag] >= difference[lag - 1]) {
            const float a = difference[lag - 2], b = difference[lag - 1], c = difference[lag];
            const float offset = .5f * (a - c) / std::max(1e-8f, a - 2 * b + c);
            meter.pitch = rate / (stride * (lag - 1 + offset));
            meter.confidence = 1 - b;
            break;
        }
    }
}

void Engine::transform(const Controls& controls, double advance) {
    const int last = size / 2;
    const float ratio = std::exp2(controls.pitch / 12);
    const float shape = std::exp2(controls.formant / 12);
    for (int i = 0; i < size; ++i) spectrum[i] = input[i] * window[i];
    fft(spectrum, false);
    int count = 0;
    for (int i = 0; i <= last; ++i) magnitude[i] = std::abs(spectrum[i]);
    for (int i = 1; i < last; ++i)
        if (magnitude[i] >= magnitude[i - 1] && magnitude[i] > magnitude[i + 1])
            peaks[count++] = i;
    for (int i = 0; i < 64; ++i) {
        const int start = i * last / 64;
        meter.bands[i] = *std::max_element(magnitude.begin() + start,
            magnitude.begin() + start + last / 64) / size;
    }
    // Smooth the power envelope across harmonics before moving the carrier.
    const int radius = std::max(2, int(180.f * size / rate));
    float power = 0;
    for (int i = 0; i <= last + radius; ++i) {
        if (i <= last) power += magnitude[i] * magnitude[i];
        if (i > 2 * radius) power -= magnitude[i - 2 * radius - 1] * magnitude[i - 2 * radius - 1];
        if (i >= radius) envelope[i - radius] = std::sqrt(std::max(0.f, power) + 1e-6f);
    }
    std::fill(shifted.begin(), shifted.end(), Bin{});
    int owner = 0;
    for (int i = 1; i < last; ++i) {
        const float angle = std::arg(spectrum[i]);
        const float expected = tau * i * advance / size;
        const float residual = std::remainder(angle - previous[i] - expected, tau);
        phase[i] = first ? angle : std::remainder(phase[i] + ratio * hop *
            (tau * i / size + residual / advance), tau);
        previous[i] = angle;
    }
    first = false;
    for (int i = 1; i < last && count; ++i) {
        while (owner + 1 < count && 2 * i > peaks[owner] + peaks[owner + 1]) ++owner;
        const int peak = peaks[owner];
        const float target = peak * ratio + i - peak;
        const int bin = int(std::round(target));
        if (bin <= 0 || bin >= last) continue;
        const int at = std::clamp(int(std::round(target / shape)), 0, last);
        const float gain = std::clamp(envelope[at] / envelope[i], .15f, 4.f);
        const float locked = phase[peak] + previous[i] - previous[peak];
        shifted[bin] += std::polar(magnitude[i] * gain, locked);
    }
    for (int i = 1; i < last; ++i) shifted[size - i] = std::conj(shifted[i]);
    fft(shifted, true);
}

float Engine::process(float sample, const Controls& controls) {
    const float dry = input[0];
    const float processed = output[cursor];
    output[cursor] = 0;
    std::move(input.begin() + 1, input.end(), input.begin());
    input.back() = sample;
    cursor = (cursor + 1) % size;
    if (cursor % hop == 0) {
        track();
        transform(controls, hop);
        for (int i = 0; i < size; ++i)
            output[(cursor + i) % size] += shifted[i].real() * window[i] * .5f;
    }
    const float target = controls.bypass ? 0 : controls.mix;
    wet += std::clamp(target - wet, -200.f / rate, 200.f / rate);
    return std::clamp(dry + wet * (processed - dry), -.98f, .98f);
}
} // namespace dial
