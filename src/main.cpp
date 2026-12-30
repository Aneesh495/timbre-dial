#include "render.hpp"
#include <charconv>
#include <iostream>
#include <stdexcept>

namespace {
using namespace dial;
void usage() {
    std::cout << "timbre demo OUT.wav [options]\n"
              << "timbre render IN.wav OUT.wav [options]\n"
              << "timbre profile OUT.dial [options]\n"
              << "timbre presets\n"
              << "options: --preset NAME | --profile FILE, --pitch 4, --formant -2, --tempo 1.2,\n"
              << "         --rate 48000, --block 256, --bypass 1, --granular 1\n";
    for (const auto& p : parameters)
        std::cout << "  --" << p.name << " " << p.low << " to " << p.high << '\n';
}

int integer(std::string_view value) {
    int x;
    auto [end, err] = std::from_chars(value.data(), value.data() + value.size(), x);
    if (err != std::errc{} || end != value.end()) throw std::invalid_argument("invalid integer");
    return x;
}
}

int main(int argc, char** argv) try {
    using namespace dial;
    const std::string_view command = argc > 1 ? argv[1] : "help";
    if (command == "help" || command == "--help") {
        usage();
        return 0;
    }
    if (command == "presets" && argc == 2) {
        for (const auto& p : presets) std::cout << p.name << '\n';
        return 0;
    }
    if (command != "render" && command != "demo" && command != "profile")
        throw std::invalid_argument("unknown command, see timbre help");
    const int output = command == "render" ? 3 : 2;
    if (argc <= output) throw std::invalid_argument("missing file path");
    Profile profile = preset(command == "demo" ? "Lift" : "Clear");
    RenderOptions options;
    for (int i = output + 1; i < argc; i += 2) {
        std::string_view key = argv[i];
        if (!key.starts_with("--") || i + 1 == argc) throw std::invalid_argument("expected --key value");
        key.remove_prefix(2);
        const char* value = argv[i + 1];
        if (key == "preset" || key == "profile") {
            if (i != output + 1) throw std::invalid_argument("select a preset or profile before overrides");
            profile = key == "preset" ? preset(value) : load(value);
        } else if (key == "block" || key == "rate") {
            if (command == "profile") throw std::invalid_argument("render option on profile");
            if (key == "rate") {
                options.rate = integer(value);
                if (!options.rate) throw std::invalid_argument("invalid output rate");
            } else options.block = integer(value);
        } else profile.set(key, value);
    }
    profile.validate();
    if (command == "profile") {
        save(profile, argv[output]);
        return 0;
    }
    Wave audio = render(command == "render" ? read(argv[2]) : demo(), profile, options);
    write(argv[output], audio);
    std::cout << "{\"mode\":\"offline\",\"frames\":" << audio.frames()
              << ",\"rate\":" << audio.rate << ",\"channels\":" << audio.channels
              << ",\"block\":" << options.block << "}\n";
} catch (const std::invalid_argument& e) {
    std::cerr << "invalid: " << e.what() << '\n';
    return 2;
} catch (const std::exception& e) {
    std::cerr << "io: " << e.what() << '\n';
    return 3;
}
