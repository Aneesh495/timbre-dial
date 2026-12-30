#include "engine.hpp"
#include "live.hpp"
#include "render.hpp"
#include "wave.hpp"
#include <cmath>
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
    for (int i = 0; i < 125; ++i) {
        if (i == 40) check(monitor.update(dial::preset("Whisper").base), "edit");
        if (i == 80) check(monitor.update({.bypass=true}), "bypass");
        for (int j = 0; j < 128; ++j) in[j] = .2f * std::sin((i * 128 + j) * .08f);
        monitor.callback(in.data(), out.data(), 128, 0, 0);
        monitor.poll();
    }
    check(monitor.done() && monitor.recording().frames() == 16000 && out.back() == 0, "safe stop");
    dial::Monitor lost(route, {});
    check(lost.callback(in.data(), out.data(), 128, paInputOverflow, 0) == paAbort &&
          lost.failed() && lost.poll().dropouts == 1, "dropout");
    dial::Monitor loopback(route, {}, 0, true);
    std::array<float, 512> delay{};
    for (int i = 0; i < 250; ++i) {
        int start = i * 128 % 512;
        loopback.callback(delay.data() + start, out.data(), 128, 0, 0);
        std::copy(out.begin(), out.end(), delay.begin() + start);
    }
    check(std::abs(loopback.roundTripMs() - 32) < .01, "loopback");
}

int main() {
    monitorTest();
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
