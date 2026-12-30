#include "live.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <thread>
#ifdef __APPLE__
#include <pa_mac_core.h>
#endif

namespace dial {
namespace {
void require(PaError code) {
    if (code != paNoError) throw std::runtime_error(Pa_GetErrorText(code));
}
void validate(Route r) {
    if (!r.consent) throw std::invalid_argument("arm input before starting");
    if (r.input < 0 || r.output < 0 || r.inputs < 1 || r.inputs > 2 ||
        r.outputs < 1 || r.outputs > 2 || r.block < 64 || r.block > 2048 ||
        r.rate < 16000 || r.rate > 96000)
        throw std::invalid_argument("invalid device, channel count, buffer or rate");
}

PaStreamParameters endpoint(int id, int channels, bool input) {
    const auto* info = Pa_GetDeviceInfo(id);
    if (!info || channels > (input ? info->maxInputChannels : info->maxOutputChannels))
        throw std::invalid_argument("device unavailable or insufficient channels");
    return PaStreamParameters{id, channels, paFloat32,
        input ? info->defaultLowInputLatency : info->defaultLowOutputLatency, nullptr};
}

int audio(const void* input, void* output, unsigned long n, const PaStreamCallbackTimeInfo* times,
          PaStreamCallbackFlags flags, void* state) {
    auto& monitor = *static_cast<Monitor*>(state);
    return monitor.callback(static_cast<const float*>(input), static_cast<float*>(output), n, flags,
        1000 * (times->outputBufferDacTime - times->inputBufferAdcTime));
}

#ifdef __APPLE__
bool alive(AudioDeviceID device) {
    AudioObjectPropertyAddress key{kAudioDevicePropertyDeviceIsAlive, kAudioObjectPropertyScopeGlobal,
                                   kAudioObjectPropertyElementMain};
    UInt32 value = 0, bytes = sizeof(value);
    return AudioObjectGetPropertyData(device, &key, 0, nullptr, &bytes, &value) == noErr && value;
}
AudioDeviceID systemDefault(AudioObjectPropertySelector selector) {
    AudioObjectPropertyAddress key{selector, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    AudioDeviceID id = 0;
    UInt32 bytes = sizeof(id);
    AudioObjectGetPropertyData(kAudioObjectSystemObject, &key, 0, nullptr, &bytes, &id);
    return id;
}
#endif
}

Monitor::Monitor(Route config, Profile settings, int seconds, bool loopback)
    : route(config), profile(std::move(settings)), current(profile.base) {
    validate(route);
    profile.validate(true);
    if (seconds < 0 || seconds > 60) throw std::invalid_argument("capture limit is 60 s");
    for (int i = 0; i < route.inputs; ++i) engines.emplace_back(route.rate);
    if (loopback) {
        capture.resize(2 * route.rate);
        probe.resize(route.rate / 10);
        double phase = 0;
        for (size_t i = 0; i < probe.size(); ++i) {
            const double t = double(i) / probe.size();
            phase += 2 * std::numbers::pi * (450 + t * 3050) / route.rate;
            probe[i] = .07f * std::sin(phase) * std::pow(std::sin(std::numbers::pi * t), 2);
        }
    } else if (seconds) capture.resize(seconds * route.rate * route.outputs);
}

bool Monitor::update(Controls settings) {
    Profile check;
    check.base = settings;
    check.validate(true);
    return controls.push(settings);
}

Stats Monitor::poll() {
    while (snapshots.pop(displayed)) {}
    return displayed;
}

int Monitor::callback(const float* input, float* output, unsigned long n,
                      PaStreamCallbackFlags flags, double hostMs) noexcept {
    const auto start = std::chrono::steady_clock::now();
    if (!input || !output || flags & (paInputOverflow | paInputUnderflow | paOutputUnderflow | paOutputOverflow)) {
        ++stats.dropouts;
        fault.store(true);
        if (output) std::fill_n(output, n * route.outputs, 0.f);
        snapshots.push(stats);
        return paAbort;
    }
    for (int i = 0; i < 63 && controls.pop(current); ++i) manual = true;
    const uint64_t count = stats.frames;
    const int ramp = route.rate / 200;
    stats.peak = 0;
    for (unsigned long i = 0; i < n; ++i) {
        if (!manual && (count + i) % engines[0].step() == 0)
            current = profile.at(double(count + i > size_t(latency()) ? count + i - latency() : 0) / route.rate);
        float values[2]{};
        const bool stop = stopping.load(std::memory_order_relaxed) ||
            (!capture.empty() && probe.empty() && (count + i + ramp) * route.outputs >= capture.size());
        fade = std::clamp(fade + (stop ? -1 : 1), 0, ramp);
        const float volume = float(fade) / ramp;
        if (!probe.empty()) {
            const auto pos = count + i;
            if (pos < capture.size()) capture[pos] = input[i * route.inputs];
            const auto delay = route.rate / 4;
            if (pos >= size_t(delay) && pos - delay < probe.size()) values[0] = probe[pos - delay];
        } else {
            for (int ch = 0; ch < route.inputs; ++ch) {
                const float x = input[i * route.inputs + ch];
                values[ch] = engines[ch].process(std::isfinite(x) ? std::clamp(x, -1.f, 1.f) : 0, current);
            }
        }
        for (int ch = 0; ch < route.outputs; ++ch) {
            float y = values[ch % route.inputs];
            if (route.inputs == 2 && route.outputs == 1) y = (values[0] + values[1]) * .5f;
            y = std::clamp(y * volume, -.9f, .9f);
            output[i * route.outputs + ch] = y;
            stats.peak = std::max(stats.peak, std::abs(y));
            const auto pos = (count + i) * route.outputs + ch;
            if (probe.empty() && pos < capture.size()) capture[pos] = y;
        }
    }
    stats.frames += n;
    ++stats.callbacks;
    stats.meter = engines[0].meters();
    stats.hostMs = hostMs;
    const double elapsed = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    stats.maxUs = std::max(stats.maxUs, elapsed);
    if (elapsed > 1e6 * n / route.rate) ++stats.misses;
    frames.store(stats.frames);
    const bool complete = (stopping.load() && !fade) ||
        (!capture.empty() && stats.frames * (probe.empty() ? route.outputs : 1) >= capture.size());
    snapshots.push(stats);
    if (complete) finished.store(true);
    return complete ? paComplete : paContinue;
}

Wave Monitor::recording() const {
    if (!done() || failed() || capture.empty() || !probe.empty())
        throw std::runtime_error("no finished recording");
    const size_t length = std::min(capture.size(), size_t(count()) * route.outputs);
    return {route.rate, route.outputs, {capture.begin(), capture.begin() + length}};
}

double Monitor::roundTripMs() const {
    if (!done() || failed() || probe.empty() || count() < capture.size())
        throw std::runtime_error("loopback incomplete");
    const int start = route.rate / 4;
    // Coarse matched filter followed by sample-level refinement.
    auto match = [&](int lag, int stride) {
        double sum = 0, a = 0, b = 0;
        for (size_t i = 0; i < probe.size(); i += stride) {
            float x = capture[start + lag + i], y = probe[i];
            sum += x * y;
            a += x * x;
            b += y * y;
        }
        return std::abs(sum) / std::sqrt(a * b + 1e-12);
    };
    int best = 0;
    double score = 0;
    for (int i = 0; i < route.rate; i += 2) {
        double x = match(i, 8);
        if (x > score) { best = i; score = x; }
    }
    int peak = best;
    score = 0;
    for (int i = std::max(0, best - 4); i <= best + 4; ++i) {
        double x = match(i, 1);
        if (x > score) { peak = i; score = x; }
    }
    if (score < .55) throw std::runtime_error("no reliable loopback correlation");
    return 1000. * peak / route.rate;
}

Devices::Devices() { require(Pa_Initialize()); }
Devices::~Devices() { Pa_Terminate(); }
void Devices::refresh() {
    require(Pa_Terminate());
    require(Pa_Initialize());
}
std::vector<Device> Devices::list() const {
    int count = Pa_GetDeviceCount();
    require(std::min(0, count));
    std::vector<Device> devices;
    for (int i = 0; i < count; ++i) {
        const auto* info = Pa_GetDeviceInfo(i);
        if (info) devices.push_back({i, info->maxInputChannels, info->maxOutputChannels,
            int(info->defaultSampleRate), info->name, i == Pa_GetDefaultInputDevice(),
            i == Pa_GetDefaultOutputDevice()});
    }
    return devices;
}

bool Devices::supported(const Route& route) const {
    const auto in = endpoint(route.input, route.inputs, true);
    const auto out = endpoint(route.output, route.outputs, false);
    return Pa_IsFormatSupported(&in, &out, route.rate) == paFormatIsSupported;
}

Stream::Stream(Route route, Profile profile, int seconds, bool loopback)
    : defaultInput(Pa_GetDefaultInputDevice()), defaultOutput(Pa_GetDefaultOutputDevice()),
      heartbeat(std::chrono::steady_clock::now()), monitor(route, std::move(profile), seconds, loopback) {
    const auto in = endpoint(route.input, route.inputs, true);
    const auto out = endpoint(route.output, route.outputs, false);
    require(Pa_IsFormatSupported(&in, &out, route.rate));
    require(Pa_OpenStream(&handle, &in, &out, route.rate, route.block, paClipOff, audio, &monitor));
    const auto status = Pa_StartStream(handle);
    if (status != paNoError) {
        Pa_CloseStream(handle);
        handle = nullptr;
        require(status);
    }
#ifdef __APPLE__
    defaultInput = systemDefault(kAudioHardwarePropertyDefaultInputDevice);
    defaultOutput = systemDefault(kAudioHardwarePropertyDefaultOutputDevice);
#endif
}

void Stream::check() {
    if (monitor.failed()) throw std::runtime_error("device dropout, refresh and re-arm");
    if (monitor.done()) return;
    if (Pa_IsStreamActive(handle) != 1) throw std::runtime_error("device stopped");
#ifdef __APPLE__
    if (!alive(PaMacCore_GetStreamInputDevice(handle)) || !alive(PaMacCore_GetStreamOutputDevice(handle)) ||
        defaultInput != int(systemDefault(kAudioHardwarePropertyDefaultInputDevice)) ||
        defaultOutput != int(systemDefault(kAudioHardwarePropertyDefaultOutputDevice)))
        throw std::runtime_error("device changed, refresh and re-arm");
#endif
    if (monitor.count() != previous) {
        previous = monitor.count();
        heartbeat = std::chrono::steady_clock::now();
    } else if (std::chrono::steady_clock::now() - heartbeat > std::chrono::seconds(1))
        throw std::runtime_error("audio heartbeat stopped");
}

void Stream::stop() {
    if (!handle) return;
    monitor.stop();
    for (int i = 0; i < 100 && Pa_IsStreamActive(handle) == 1; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if (Pa_IsStreamActive(handle) == 1) Pa_AbortStream(handle);
    Pa_CloseStream(handle);
    handle = nullptr;
}
Stream::~Stream() { stop(); }
} // namespace dial
