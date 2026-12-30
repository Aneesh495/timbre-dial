#include "engine.hpp"
#include "wave.hpp"
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) try {
    if (argc != 3 || std::string(argv[1]) != "demo")
        throw std::invalid_argument("usage: timbre demo output.wav");
    auto audio = dial::demo();
    dial::Engine engine(audio.rate);
    dial::Controls controls{.pitch = 4};
    for (size_t i = 0; i < audio.frames() + engine.latency(); ++i) {
        const float result = engine.process(i < audio.frames() ? audio.samples[i] : 0, controls);
        if (i >= size_t(engine.latency())) audio.samples[i - engine.latency()] = result;
    }
    dial::write(argv[2], audio);
    std::cout << audio.frames() << " frames\n";
} catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << '\n';
    return 2;
}
