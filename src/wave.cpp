#include "wave.hpp"
#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <numbers>
#include <stdexcept>
#include <unistd.h>

namespace dial {
namespace {
constexpr size_t maxSamples = 48000000;
uint32_t number(std::istream& in, int length) {
    uint32_t value = 0;
    for (int i = 0; i < length; ++i) {
        int byte = in.get();
        if (byte < 0) throw std::runtime_error("truncated WAV");
        value |= uint32_t(byte) << (i * 8);
    }
    return value;
}
std::string id(std::istream& in) {
    char label[4];
    if (!in.read(label, 4)) throw std::runtime_error("missing WAV chunk");
    return {label, 4};
}
void put(std::ostream& out, uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) out.put(char(value >> (8 * i)));
}
}

Wave read(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (id(in) != "RIFF") throw std::runtime_error("expected RIFF");
    const auto length = number(in, 4);
    if (length + 8ull != std::filesystem::file_size(path) || id(in) != "WAVE")
        throw std::runtime_error("invalid WAV length or type");
    Wave wave;
    int bits = 0, format = 0, align = 0;
    while (in) {
        auto name = id(in);
        const auto bytes = number(in, 4);
        const auto end = uint64_t(in.tellg()) + bytes + bytes % 2;
        if (end > length + 8ull) throw std::runtime_error("invalid chunk size");
        if (name == "fmt ") {
            if (format || bytes < 16) throw std::runtime_error("invalid format chunk");
            format = number(in, 2);
            wave.channels = number(in, 2);
            wave.rate = number(in, 4);
            number(in, 4);
            align = number(in, 2);
            bits = number(in, 2);
            if (wave.channels < 1 || wave.channels > 2 || wave.rate < 8000 || wave.rate > 96000 ||
                align != wave.channels * bits / 8 ||
                !((format == 1 && (bits == 16 || bits == 24 || bits == 32)) || (format == 3 && bits == 32)))
                throw std::runtime_error("expected mono/stereo PCM16, PCM24, PCM32 or float WAV");
        } else if (name == "data") {
            if (!format || !bytes || bytes % align || bytes / (bits / 8) > maxSamples)
                throw std::runtime_error("invalid or oversized WAV data");
            wave.samples.resize(bytes / (bits / 8));
            for (float& value : wave.samples) {
                uint32_t raw = number(in, bits / 8);
                value = format == 3 ? std::bit_cast<float>(raw) :
                    float(int32_t(raw << (32 - bits))) / 2147483648.f;
                if (!std::isfinite(value) || std::abs(value) > 1)
                    throw std::runtime_error("sample outside finite unit range");
            }
            return wave;
        }
        in.seekg(end);
    }
    throw std::runtime_error("missing WAV data");
}

void publish(const std::filesystem::path& path, const std::function<void(std::ostream&)>& render) {
    auto temporary = path.string() + ".XXXXXX";
    int fd = mkstemp(temporary.data());
    if (fd < 0) throw std::runtime_error("cannot stage WAV");
    close(fd);
    try {
        std::ofstream out(temporary, std::ios::binary);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        render(out);
        out.close();
        if (link(temporary.c_str(), path.c_str()) != 0)
            throw std::runtime_error("cannot publish file, check destination or existing file");
    } catch (...) {
        unlink(temporary.c_str());
        throw;
    }
    unlink(temporary.c_str());
}

void write(const std::filesystem::path& path, const Wave& audio) {
    if (audio.samples.empty() || audio.samples.size() > maxSamples)
        throw std::runtime_error("invalid output size");
    publish(path, [&](std::ostream& out) {
        const auto bytes = audio.samples.size() * 4;
        out.write("RIFF", 4);
        put(out, bytes + 36, 4);
        out.write("WAVEfmt ", 8);
        put(out, 16, 4);
        put(out, 3, 2);
        put(out, audio.channels, 2);
        put(out, audio.rate, 4);
        put(out, audio.rate * audio.channels * 4, 4);
        put(out, audio.channels * 4, 2);
        put(out, 32, 2);
        out.write("data", 4);
        put(out, bytes, 4);
        for (float sample : audio.samples) put(out, std::bit_cast<uint32_t>(sample), 4);
    });
}

Wave demo() {
    Wave audio;
    double phase = 0;
    for (int i = 0; i < 3 * audio.rate; ++i) {
        const double t = double(i) / audio.rate;
        phase += 2 * std::numbers::pi * (155 + 22 * std::sin(5 * t)) / audio.rate;
        double value = 0;
        for (int h = 1; h <= 20; ++h) {
            double center = 580 + 220 * std::sin(4 * t);
            value += std::sin(phase * h) * std::exp(-std::pow((h * 155 - center) / 240, 2));
        }
        audio.samples.push_back(.12 * value * std::pow(std::sin(3.14 * t), 2));
    }
    return audio;
}
} // namespace dial
