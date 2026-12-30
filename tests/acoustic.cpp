// Opt-in acoustic measurement. PCM is passed only to the local analysis pipe.
#include "live.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <thread>
#include <unistd.h>
#include <sys/stat.h>

namespace {
constexpr int rate = 48000;
constexpr int period = rate / 2;
constexpr int width = rate / 10;
constexpr int pulses = 4;
constexpr int total = (pulses + 2) * period;
struct Capture {
    std::array<float, width> chirp{};
    std::array<float, total> input{};
    int frames = 0, calls = 0, dropouts = 0, late = 0;
    double host = 0;
    std::atomic<bool> done{false};

    explicit Capture(double peak) {
        double phase = 0;
        for (int i = 0; i < width; ++i) {
            const double t = double(i) / width;
            phase += 2 * std::numbers::pi * (450 + t * 3050) / rate;
            chirp[i] = peak * std::sin(phase) * std::pow(std::sin(std::numbers::pi * t), 2);
        }
    }
};

int callback(const void* in, void* out, unsigned long n, const PaStreamCallbackTimeInfo* stamp,
             PaStreamCallbackFlags flags, void* context) {
    auto& c = *static_cast<Capture*>(context);
    const auto start = std::chrono::steady_clock::now();
    auto* source = static_cast<const float*>(in);
    auto* dest = static_cast<float*>(out);
    if (!source || !dest || flags & (paInputOverflow | paInputUnderflow | paOutputOverflow | paOutputUnderflow)) {
        ++c.dropouts;
        if (dest) std::fill_n(dest, n * 2, 0.f);
        c.done = true;
        return paAbort;
    }
    for (unsigned long i = 0; i < n; ++i) {
        int pos = c.frames + int(i);
        float y = 0;
        if (pos < total) {
            c.input[pos] = source[i];
            if (pos >= period && pos < (pulses + 1) * period && pos % period < width)
                y = c.chirp[pos % period];
        }
        dest[2*i] = dest[2*i+1] = y;
    }
    ++c.calls;
    c.frames += n;
    c.host = 1000 * (stamp->outputBufferDacTime - stamp->inputBufferAdcTime);
    if (std::chrono::steady_clock::now() - start > std::chrono::duration<double>(double(n)/rate)) ++c.late;
    if (c.frames < total) return paContinue;
    c.done = true;
    return paComplete;
}

void require(PaError result) {
    if (result != paNoError) throw std::runtime_error(Pa_GetErrorText(result));
}
}

int main(int argc, char** argv) try {
    struct stat pipe{};
    if (argc != 7 || std::string_view(argv[1]) != "--arm" || std::string_view(argv[2]) != "yes" ||
        fstat(STDOUT_FILENO, &pipe) != 0 || !S_ISFIFO(pipe.st_mode)) return 2;
    const int input = std::stoi(argv[3]), output = std::stoi(argv[4]), block = std::stoi(argv[5]);
    if (block != 128 && block != 256 && block != 512) return 2;
    const double peak = std::stod(argv[6]);
    if (!(peak > 0 && peak <= .24)) return 2;
    dial::Devices devices;
    auto params = [&](int id, bool in) {
        auto* info = Pa_GetDeviceInfo(id);
        if (!info || std::string_view(info->name) != (in ? "MacBook Air Microphone" : "MacBook Air Speakers"))
            throw std::runtime_error("unexpected endpoint");
        return PaStreamParameters{id, in ? 1 : 2, paFloat32, in ? info->defaultLowInputLatency :
            info->defaultLowOutputLatency, nullptr};
    };
    const auto in = params(input, true), out = params(output, false);
    auto c = std::make_unique<Capture>(peak);
    PaStream* handle = nullptr;
    std::cerr << "opening\n";
    require(Pa_OpenStream(&handle, &in, &out, rate, block, paClipOff, callback, c.get()));
    std::cerr << "starting\n";
    auto code = Pa_StartStream(handle);
    if (code != paNoError) { Pa_CloseStream(handle); require(code); }
    std::cerr << "running\n";
    for (int i = 0; i < 500 && !c->done; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (!c->done) {
        std::cerr << "aborting\n";
        Pa_AbortStream(handle);
    }
    std::cerr << "closing\n";
    require(Pa_CloseStream(handle));
    std::cerr << "closed\n";
    if (c->frames < total || c->dropouts || c->late) throw std::runtime_error("incomplete probe");
    std::cerr << c->frames << ' ' << c->calls << ' ' << c->host << ' ' << c->late << ' ' << c->dropouts << '\n';
    if (std::fwrite(c->chirp.data(), sizeof(float), width, stdout) != width ||
        std::fwrite(c->input.data(), sizeof(float), total, stdout) != total) return 3;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 3;
}
