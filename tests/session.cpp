#include "live.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    auto source = dial::read(argv[1]);
    int block = std::stoi(argv[2]);
    const int rate = source.rate;
    dial::Route config{.input=0, .output=1, .rate=rate, .block=block,
                       .inputs=source.channels, .outputs=1, .consent=true};
    dial::Monitor monitor(config, dial::preset("Lift"));
    dial::Wave output{rate, 1, std::vector<float>(source.frames())};
    std::ofstream rows(std::string(argv[3]) + ".csv");
    rows.exceptions(std::ios::failbit | std::ios::badbit);
    rows << "first,frames,elapsed_us,misses,dropouts,preset,peak,f0,confidence\n";
    std::string name = "Lift";
    auto switchAt = [&](size_t first, size_t frame, std::string target) {
        if (first >= frame && first < frame + block) {
            auto preset = target == "Bypass" ? dial::Profile{} : dial::preset(target);
            preset.base.bypass = target == "Bypass";
            if (!monitor.update(preset.base)) throw std::runtime_error("queue full");
            name = target;
        }
    };
    for (size_t i = 0; i < source.frames(); i += block) {
        switchAt(i, rate, "Whisper");
        switchAt(i, 2 * rate, "Bypass");
        switchAt(i, 3 * rate, "Choir");
        auto n = std::min<size_t>(block, source.frames() - i);
        const auto start = std::chrono::steady_clock::now();
        monitor.callback(source.samples.data() + i * source.channels, output.samples.data() + i, n, 0, 0);
        const auto elapsed = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start);
        const auto stats = monitor.poll();
        if (stats.frames != i + n || stats.dropouts) throw std::runtime_error("clock");
        rows << i << ',' << n << ',' << elapsed.count() << ',' << stats.misses << ',' << stats.dropouts
             << ',' << name << ',' << stats.peak << ',' << stats.meter.pitch << ',' << stats.meter.confidence << '\n';
    }
    rows.close();
    dial::write(argv[3], output);
}
