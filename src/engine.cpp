#include "engine.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace dial {
namespace {
constexpr float tau = 2 * std::numbers::pi_v<float>;
int windowSize(double rate) {
    if (!(rate >= 1000 && rate <= 768000)) throw std::invalid_argument("rate must be 1000 to 768000 Hz");
    int size = 512;
    while (size * 48000 < rate * 1024) size *= 2;
    return size;
}
}

Engine::Engine(double sampleRate)
    : rate(sampleRate), size(windowSize(rate)), hop(size / 4),
      input(size), ring(size), output(size), window(size), phase(size), harmony(size),
      doublePhase(size), previous(size),
      magnitude(size), envelope(size), priorPower(size), spectrum(size), shifted(size), roots(size / 2),
      order(size), peaks(size), difference(size) {
    for (int i = 0; i < size; ++i) {
        window[i] = std::sin(tau * i / (2 * size));
        order[i] = (order[i / 2] >> 1) | ((i & 1) * (size / 2));
        if (i < size / 2) roots[i] = std::polar(1.f, -tau * i / size);
    }
}

void Engine::reset() {
    for (auto* data : {&input, &ring, &output, &phase, &harmony, &doublePhase, &previous, &priorPower})
        std::fill(data->begin(), data->end(), 0);
    meter = {};
    active = {};
    cursor = 0;
    first = true;
    random = 12619;
    wet = low = last = previousEnergy = robotPhase = 0;
    gate = gain = 1;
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
    const int stride = std::max(1, int(rate / 12000));
    const int limit = std::min(size / (2 * stride), int(rate / (75 * stride)));
    const int low = std::max(2, int(rate / (650 * stride)));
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
    for (int i = 0; i < size; ++i) spectrum[i] = input[i] * window[i];
    fft(spectrum, false);
    int count = 0;
    for (int i = 0; i <= last; ++i) magnitude[i] = std::abs(spectrum[i]);
    for (int i = 1; i < last; ++i)
        if (magnitude[i] >= magnitude[i - 1] && magnitude[i] > magnitude[i + 1])
            peaks[count++] = i;
    peaks[count] = 0;
    for (int i = 0; i < 64; ++i) {
        const int start = i * last / 64;
        meter.bands[i] = *std::max_element(magnitude.begin() + start,
            magnitude.begin() + start + last / 64) / size;
    }
    // Smooth the power envelope across harmonics before moving the carrier.
    const int radius = std::max(2, int(135.f * size / rate));
    double power = 0, energy = 0, flux = 0;
    for (int i = 0; i <= last + radius; ++i) {
        if (i <= last) {
            const double m = magnitude[i];
            power += m * m;
            energy += m * m;
            flux += std::max(0., m - priorPower[i]) * m;
            priorPower[i] = m;
        }
        if (i > 2 * radius) {
            const double m = magnitude[i - 2 * radius - 1];
            power -= m * m;
        }
        if (i >= radius) envelope[i - radius] = std::sqrt(std::max(0., power) + 1e-9);
    }
    // Two box passes give a triangular kernel. A hard edge can put an
    // entire harmonic in one estimate and omit it in the adjacent bin.
    power = 0;
    for (int i = 0; i <= last + radius; ++i) {
        if (i <= last) power += envelope[i];
        if (i > 2 * radius) power -= envelope[i - 2 * radius - 1];
        if (i >= radius) difference[i - radius] = std::max(1e-5f, float(power / (2 * radius + 1)));
    }
    std::copy_n(difference.begin(), last + 1, envelope.begin());
    const float attack = std::clamp(float(flux / (energy + 1e-9) - .42) * 2, 0.f, 1.f);
    const float body = std::clamp(float(energy / (previousEnergy + 1e-8) - 1.6) * .5f, 0.f, 1.f);
    previousEnergy = energy;
    const float preserve = controls.transient * std::max(attack, body);
    if (preserve > .55f) first = true;
    std::fill(shifted.begin(), shifted.end(), Bin{});
    const float ratio = std::exp2(controls.pitch / 12);
    addVoice(phase, ratio, 1, advance);
    if (controls.harmony > 0)
        addVoice(harmony, ratio * std::exp2(controls.interval / 12), controls.harmony * .7f, advance);
    if (controls.doubling > 0)
        addVoice(doublePhase, ratio * 1.009f, controls.doubling * .65f, advance);
    const bool neutral = controls.pitch == 0 && controls.formant == 0 &&
        controls.harmony == 0 && controls.doubling == 0 && advance == hop;
    robotPhase = std::remainder(robotPhase + tau * 112 * hop / rate, tau);
    for (int i = 1; i < last; ++i) {
        previous[i] = std::arg(spectrum[i]);
        const float hz = i * rate / size;
        float direct = neutral ? 1.f : preserve;
        if (!meter.pitch && advance == hop && hz > 2500) direct = std::max(direct, .85f);
        Bin sample = shifted[i] * (1 - direct) + spectrum[i] * direct;
        if (controls.breath > 0) {
            random = 1664525u * random + 1013904223u;
            const float angle = tau * (random >> 8) / 16777216.f;
            sample = sample * (1 - controls.breath) +
                std::polar(magnitude[i] * controls.breath, angle);
        }
        if (controls.robot > 0) {
            const int harmonic = int(std::round(hz / 112));
            const float distance = std::abs(hz - harmonic * 112);
            const float carrier = std::max(0., 1 - distance * size / rate);
            sample = sample * (1 - controls.robot) +
                std::polar(controls.robot * envelope[i] * carrier * .6f, harmonic * robotPhase);
        }
        const float peak = 1 / (1 + std::pow((hz - 1250.f) / 470.f, 2.f));
        const float sibilance = std::clamp((hz - 4000) / 2200, 0.f, 1.f);
        const float emphasis = std::exp2((controls.resonance * peak - controls.deess * 15 * sibilance) / 6);
        shifted[i] = sample * emphasis;
        shifted[size - i] = std::conj(shifted[i]);
    }
    first = false;
    fft(shifted, true);
    if (controls.granular) grains(ratio);
}

void Engine::addVoice(std::vector<float>& phases, float ratio, float amount, double advance) {
    const int last = size / 2;
    const float shape = std::exp2(active.formant / 12);
    int owner = 0;
    for (int i = 1; i < last; ++i) {
        const float angle = std::arg(spectrum[i]);
        const float expected = tau * i * advance / size;
        const float residual = std::remainder(angle - previous[i] - expected, tau);
        phases[i] = first ? angle : std::remainder(phases[i] + ratio * hop *
            (tau * i / size + residual / advance), tau);
    }
    // Keep the peak's local lobe intact. Rounding all bins independently
    // would split neighboring bins across unrelated phases.
    for (int i = 1; i < last; ++i) {
        while (owner + 1 < int(peaks.size()) && peaks[owner + 1] &&
               2 * i > peaks[owner] + peaks[owner + 1]) ++owner;
        const int peak = peaks[owner];
        if (!peak) break;
        const float target = peak * ratio + i - peak;
        const int bin = int(std::round(target));
        if (bin <= 0 || bin >= last) continue;
        const float at = std::clamp(peak * ratio / shape, 0.f, float(last - 1));
        const int lo = int(at);
        const float desired = std::lerp(envelope[lo], envelope[lo + 1], at - lo);
        const float correction = std::clamp(std::pow(desired / envelope[peak], 1.35f), .08f, 8.f);
        const float locked = phases[peak] + std::arg(spectrum[i]) - std::arg(spectrum[peak]);
        shifted[bin] += std::polar(magnitude[i] * correction * amount, locked);
    }
}

void Engine::grains(float ratio) {
    // A pair of half-window grains overlap at every sample. Centering
    // leaves enough source on both sides for the full octave range.
    std::fill(shifted.begin(), shifted.end(), Bin{});
    for (int i = -hop; i < hop; ++i) {
        const float pos = std::clamp(size / 2 + i * ratio, 0.f, float(size - 1));
        const int left = int(pos);
        const float sample = std::lerp(input[left], input[std::min(left + 1, size - 1)], pos - left);
        const float weight = std::cos(tau * i / (4 * hop));
        const int index = size / 2 + i;
        shifted[index] = 2 * weight * weight * sample / window[index];
    }
}

void Engine::frame(const Controls& controls, double advance) {
    track();
    active = controls;
    transform(controls, advance);
    for (int i = 0; i < size; ++i)
        output[(cursor + i) % size] += shifted[i].real() * window[i] * .5f;
}

float Engine::finish(float dry, float processed, const Controls& controls) {
    const float target = controls.bypass ? 0 : controls.mix;
    wet += std::clamp(target - wet, float(-200 / rate), float(200 / rate));
    const float threshold = std::pow(10.f, controls.gate / 20);
    const float open = controls.gate <= -80 || std::abs(dry) > threshold ? 1.f : 0.f;
    gate += (open - gate) * (open ? 800.f : 22.f) / rate;
    low += std::min(.95, 30000 / rate) * (processed - low);
    const float high = processed - low;
    if (controls.granular) {
        processed -= high * controls.deess * .8f;
        processed += (low - high) * controls.resonance / 28;
    }
    const float drive = 1 + controls.drive * 8;
    if (controls.drive) processed = std::tanh(processed * drive) / std::tanh(drive);
    gain += (std::exp2(controls.gain / 6.0206f) - gain) * 300.f / rate;
    processed *= gate * gain;
    const float mixed = dry + wet * (processed - dry);
    // A slew bound catches discontinuous edits and corrupt single samples.
    const float safe = std::clamp(mixed, -.98f, .98f);
    last = wet == 0 ? safe : last + std::clamp(safe - last, -.72f, .72f);
    return last;
}

float Engine::emit(float dry, const Controls& controls) {
    const float value = output[cursor];
    output[cursor] = 0;
    cursor = (cursor + 1) % size;
    return finish(dry, value, controls);
}

float Engine::process(float sample, const Controls& controls) {
    const float dry = ring[cursor];
    ring[cursor] = sample;
    const auto value = emit(dry, controls);
    if (cursor % hop == 0) {
        for (int i = 0; i < size; ++i) input[i] = ring[(cursor + i) % size];
        frame(controls, hop);
    }
    return value;
}
} // namespace dial
