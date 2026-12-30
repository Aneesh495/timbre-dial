#include "render.hpp"
#include "engine.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace dial {
namespace {
size_t checkedSize(double frames, int channels) {
    if (frames < .5 || frames * channels > 48000000)
        throw std::invalid_argument("output exceeds sample limit or is empty");
    return std::llround(frames);
}

float sample(const Wave& audio, int channel, int64_t frame) {
    if (frame < 0 || size_t(frame) >= audio.frames()) return 0;
    return audio.samples[frame * audio.channels + channel];
}

float interpolate(const Wave& audio, int channel, double t) {
    const auto start = int64_t(std::floor(t));
    return std::lerp(sample(audio, channel, start), sample(audio, channel, start + 1), t - start);
}

void checkCancelled(const RenderOptions& options) {
    if (options.cancelled && options.cancelled->load())
        throw std::runtime_error("render cancelled");
}
}

Wave resample(const Wave& source, int rate) {
    if (rate < 8000 || rate > 96000) throw std::invalid_argument("invalid destination rate");
    Wave audio{rate, source.channels, {}};
    const double step = double(source.rate) / rate;
    const auto frames = checkedSize(source.frames() / step, audio.channels);
    audio.samples.resize(frames * audio.channels);
    const double cutoff = std::min(1., 1 / step) * .94;
    const int radius = int(std::ceil(12 / cutoff));
    for (size_t i = 0; i < frames; ++i) {
        const double center = i * step;
        const int64_t start = int64_t(center);
        double sum = 0, data[2]{};
        for (int j = -radius; j <= radius; ++j) {
            const double x = (start + j - center) * std::numbers::pi;
            const double weight = (x == 0 ? cutoff : std::sin(x * cutoff) / x) *
                (.5 + .5 * std::cos(x / (radius + 1)));
            sum += weight;
            for (int ch = 0; ch < audio.channels; ++ch)
                data[ch] += weight * sample(source, ch, start + j);
        }
        for (int ch = 0; ch < audio.channels; ++ch)
            audio.samples[i * audio.channels + ch] = std::clamp(data[ch] / sum, -1., 1.);
    }
    return audio;
}

Wave render(const Wave& source, const Profile& profile, RenderOptions options) {
    profile.validate();
    if (options.block < 16 || options.block > 4096)
        throw std::invalid_argument("block must be 16 to 4096");
    if (source.channels < 1 || source.channels > 2 || source.samples.size() % source.channels)
        throw std::invalid_argument("invalid channel layout");
    if (options.rate && options.rate != source.rate)
        return render(resample(source, options.rate), profile, options);
    const auto frames = checkedSize(source.frames() / profile.tempo, source.channels);
    Wave result{source.rate, source.channels, std::vector<float>(frames * source.channels)};
    for (int ch = 0; ch < source.channels; ++ch) {
        Engine engine(source.rate);
        const int window = engine.latency(), hop = engine.step();
        // Feed the live path at unit speed. For other speeds the output
        // clock is authoritative. Derive every source position from it.
        if (profile.tempo == 1) {
            for (size_t block = 0; block < frames + window; block += options.block) {
                checkCancelled(options);
                const auto end = std::min(block + options.block, frames + window);
                for (size_t i = block; i < end; ++i) {
                    const Controls c = profile.at(double(i > size_t(window) ? i - window : 0) / source.rate);
                    float y = engine.process(sample(source, ch, i), c);
                    if (i >= size_t(window)) result.samples[(i - window) * source.channels + ch] = y;
                }
            }
        } else {
            for (int64_t i = -window; i < int64_t(frames); ++i) {
                if (i % options.block == 0) checkCancelled(options);
                const Controls c = profile.at(std::max(0., double(i) / source.rate));
                if (i % hop == 0) {
                    auto input = engine.analysis();
                    const double start = (i + window / 2) * profile.tempo - window / 2;
                    for (int j = 0; j < window; ++j)
                        input[j] = interpolate(source, ch, start + j);
                    engine.frame(c, hop * profile.tempo);
                }
                const float y = engine.emit(interpolate(source, ch, i * profile.tempo), c);
                if (i >= 0) result.samples[i * source.channels + ch] = y;
            }
        }
    }
    return result;
}
} // namespace dial
