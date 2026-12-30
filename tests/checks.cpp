#include "engine.hpp"
#include "wave.hpp"
#include <cmath>
#include <stdexcept>

int main() {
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
