#include "engine.hpp"
#include "live.hpp"
#include "render.hpp"
#include "wave.hpp"
#include <cmath>
#include <cstdlib>
#include <unistd.h>
#include <stdexcept>

void check(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}

void monitorTest() {
    dial::Route route{.input=0, .output=1, .rate=16000, .block=128, .outputs=1};
    bool blocked = false;
    try { dial::Monitor m(route, {}); } catch (const std::invalid_argument&) { blocked = true; }
    check(blocked, "unarmed");
    route.consent = true;
    dial::Monitor monitor(route, {}, 1);
    std::array<float, 128> in{}, out{};
    std::vector<float> expected;
    for (int i = 0; i < 125; ++i) {
        if (i == 40) check(monitor.update(dial::preset("Whisper").base), "edit");
        if (i == 80) check(monitor.update({.bypass=true}), "bypass");
        for (int j = 0; j < 128; ++j) in[j] = .2f * std::sin((i * 128 + j) * .08f);
        monitor.callback(in.data(), out.data(), 128, 0, 0);
        expected.insert(expected.end(), out.begin(), out.end());
        monitor.poll();
    }
    check(monitor.done() && monitor.recording().frames() == 16000 && out.back() == 0, "safe stop");
    // Capture only our synthetic signal. Compare every exported sample to
    // the signal emitted by the callback and protect an existing take.
    auto temporary = (std::filesystem::temp_directory_path() / "timbre.XXXXXX").string();
    check(mkdtemp(temporary.data()), "test directory");
    auto file = std::filesystem::path(temporary) / "recording.wav";
    try {
        auto take = monitor.recording();
        check(take.samples == expected, "captured output");
        dial::write(file, take);
        check(dial::read(file).samples == take.samples, "recording round trip");
        bool collision = false;
        try { dial::write(file, dial::demo()); }
        catch (const std::runtime_error&) { collision = true; }
        check(collision && dial::read(file).samples == take.samples, "collision rollback");
    } catch (...) {
        std::filesystem::remove_all(temporary);
        throw;
    }
    std::filesystem::remove_all(temporary);
    dial::Monitor lost(route, {}, 1);
    check(lost.callback(in.data(), out.data(), 128, paInputOverflow, 0) == paAbort &&
          lost.failed() && lost.poll().dropouts == 1, "dropout");
    bool discarded = false;
    try { lost.recording(); } catch (const std::runtime_error&) { discarded = true; }
    check(discarded, "failed take is unavailable");
    dial::Monitor loopback(route, {}, 0, true);
    std::array<float, 512> delay{};
    for (int i = 0; i < 250; ++i) {
        int start = i * 128 % 512;
        loopback.callback(delay.data() + start, out.data(), 128, 0, 0);
        std::copy(out.begin(), out.end(), delay.begin() + start);
    }
    check(std::abs(loopback.roundTripMs() - 32) < .01, "loopback");
}

void boundaryTest() {
    dial::RingBuffer<int, 3> ring;
    int value = 0;
    check(ring.push(1) && ring.push(2) && !ring.push(3), "queue bound");
    check(ring.pop(value) && value == 1 && ring.push(3), "wrap");
    check(ring.pop(value) && value == 2 && ring.pop(value) && value == 3 && !ring.pop(value), "order");
    dial::Route stereo{.input=0, .output=1, .rate=48000, .block=256, .inputs=2, .outputs=1, .consent=true};
    dial::Monitor downmix(stereo, dial::preset("Clear"));
    std::array<float, 512> input{};
    std::array<float, 256> output{};
    for (int i = 0; i < 256; ++i) {
        input[2*i] = .3f;
        input[2*i+1] = -.3f;
    }
    for (int i = 0; i < 10; ++i) downmix.callback(input.data(), output.data(), 256, 0, 0);
    for (float x : output) check(std::abs(x) < 1e-6, "downmix");
    downmix.stop();
    check(downmix.callback(input.data(), output.data(), 256, 0, 0) == paComplete, "stop");
    check(output.back() == 0, "fade");
    dial::Monitor missing(stereo, {});
    check(missing.callback(nullptr, output.data(), 256, 0, 0) == paAbort, "missing input");
    check(missing.failed() && missing.count() == 0, "fault isolation");
    std::atomic<bool> cancelled{true};
    bool stopped = false;
    try { dial::render(dial::demo(), {}, {.cancelled=&cancelled}); }
    catch (const std::runtime_error&) { stopped = true; }
    check(stopped, "cancel");
}

int main() {
    monitorTest();
    boundaryTest();
    auto p = dial::load(std::filesystem::path(__FILE__).parent_path().parent_path() / "presets/arc.dial");
    check(p.at(.5).pitch == 2.5f, "lane interpolation");
    const auto audio = dial::demo();
    auto a = dial::render(audio, p, {.block=97});
    auto b = dial::render(audio, p, {.block=512});
    check(a.samples == b.samples, "block independence");
    p.tempo = .77;
    check(dial::render(audio, p).frames() == size_t(std::llround(audio.frames() / .77)), "tempo");
    for (int rate : {16000, 44100, 48000, 96000}) {
        dial::Engine engine(rate);
        const auto audio = dial::demo();
        for (int i = 0; i < rate; ++i) {
            auto value = engine.process(audio.samples[i], {.bypass = true});
            if (i >= engine.latency() && value != audio.samples[i - engine.latency()])
                throw std::runtime_error("dry identity");
        }
        for (int i = 0; i < rate; ++i) engine.process(.3f * std::sin(6.2831853 * 220 * i / rate), {});
        if (std::abs(engine.meters().pitch - 220) > 2) throw std::runtime_error("pitch");
    }
}
