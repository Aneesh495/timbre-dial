#pragma once
#include "engine.hpp"
#include "wave.hpp"
#include <atomic>
#include <chrono>
#include <memory>
#include <portaudio.h>

namespace dial {
template<class T, size_t Slots>
class RingBuffer {
    static_assert(std::atomic<size_t>::is_always_lock_free);
    std::array<T, Slots> data{};
    alignas(64) std::atomic<size_t> head{0};
    alignas(64) std::atomic<size_t> tail{0};
public:
    bool push(const T& item) {
        const auto h = head.load(std::memory_order_relaxed);
        const auto next = (h + 1) % Slots;
        if (next == tail.load(std::memory_order_acquire)) return false;
        data[h] = item;
        head.store(next, std::memory_order_release);
        return true;
    }
    bool pop(T& item) {
        const auto t = tail.load(std::memory_order_relaxed);
        if (t == head.load(std::memory_order_acquire)) return false;
        item = data[t];
        tail.store((t + 1) % Slots, std::memory_order_release);
        return true;
    }
};

struct Route {
    int input = -1, output = -1;
    int rate = 48000, block = 256, inputs = 1, outputs = 2;
    bool consent = false;
};
struct Stats {
    uint64_t frames = 0, callbacks = 0, misses = 0, dropouts = 0;
    double maxUs = 0, hostMs = 0;
    float peak = 0;
    Meter meter;
};
struct Device {
    int id, inputs, outputs, rate;
    std::string name;
    bool defaultInput, defaultOutput;
};

class Monitor {
    Route route;
    Profile profile;
    std::vector<Engine> engines;
    RingBuffer<Controls, 64> controls;
    RingBuffer<Stats, 64> snapshots;
    Stats stats, displayed;
    Controls current;
    std::atomic<bool> stopping{false};
    std::atomic<bool> fault{false};
    std::atomic<uint64_t> frames{0};
    std::atomic<bool> finished{false};
    std::vector<float> capture, probe;
    int fade = 0;
    bool manual = false;
public:
    Monitor(Route config, Profile settings, int recordSeconds = 0, bool loopback = false);
    bool update(Controls settings);
    Stats poll();
    int latency() const { return engines[0].latency(); }
    bool failed() const { return fault.load(); }
    bool done() const { return finished.load(); }
    void stop() { stopping.store(true); }
    uint64_t count() const { return frames.load(); }
    int callback(const float* input, float* output, unsigned long n,
                 PaStreamCallbackFlags flags, double hostMs) noexcept;
    Wave recording() const;
    double roundTripMs() const;
};

class Devices {
public:
    Devices();
    ~Devices();
    Devices(const Devices&) = delete;
    void refresh();
    std::vector<Device> list() const;
    bool supported(const Route& route) const;
};

class Stream {
    PaStream* handle = nullptr;
    int defaultInput, defaultOutput;
    std::chrono::steady_clock::time_point heartbeat;
    uint64_t previous = 0;
public:
    Monitor monitor;
    Stream(Route route, Profile profile, int seconds = 0, bool loopback = false);
    ~Stream();
    void check();
    void stop();
};
} // namespace dial
