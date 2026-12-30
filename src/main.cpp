#include "render.hpp"
#include "live.hpp"
#include <csignal>
#include <thread>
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
              << "timbre devices\n"
              << "timbre formats IN_ID OUT_ID\n"
              << "timbre monitor IN_ID OUT_ID --arm yes --switch-demo yes --seconds 5\n"
              << "timbre monitor IN_ID OUT_ID --arm yes [--seconds 10] [--record FILE] [options]\n"
              << "timbre loopback IN_ID OUT_ID --arm yes [--rate 48000] [--block 256]\n"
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
volatile std::sig_atomic_t interrupted = 0;
void interrupt(int) { interrupted = 1; }

int live(int argc, char** argv) {
    const std::string_view command = argv[1];
    if (command == "devices") {
        if (argc != 2) throw std::invalid_argument("devices takes no arguments");
        Devices devices;
        for (auto& d : devices.list())
            std::cout << d.id << "  " << d.name << "  in=" << d.inputs << " out=" << d.outputs
                      << " rate=" << d.rate << (d.defaultInput ? " default-in" : "")
                      << (d.defaultOutput ? " default-out" : "") << '\n';
        return 0;
    }
    if (command == "formats") {
        if (argc != 4) throw std::invalid_argument("expected input and output IDs");
        Devices devices;
        Route route{.input=integer(argv[2]), .output=integer(argv[3])};
        for (auto& d : devices.list()) if (d.id == route.output) route.outputs = std::min(d.outputs, 2);
        for (int rate : {16000, 24000, 44100, 48000, 96000}) {
            route.rate = rate;
            std::cout << rate << " Hz  " << route.inputs << " -> " << route.outputs
                      << (devices.supported(route) ? "  supported" : "  unavailable") << '\n';
        }
        return 0;
    }
    if (argc < 6) throw std::invalid_argument("explicit endpoints and --arm yes required");
    Route route{.input=integer(argv[2]), .output=integer(argv[3])};
    bool probe = command == "loopback";
    Profile profile;
    bool switching = false;
    std::string record;
    int seconds = 10;
    for (int i = 4; i < argc; i += 2) {
        if (i + 1 >= argc) throw std::invalid_argument("missing option value");
        std::string_view key = argv[i], value = argv[i + 1];
        if (key == "--arm") route.consent = value == "yes";
        else if (key == "--block") route.block = integer(value);
        else if (key == "--rate") route.rate = integer(value);
        else if (key == "--inputs") route.inputs = integer(value);
        else if (key == "--outputs") route.outputs = integer(value);
        else if (probe) throw std::invalid_argument("invalid loopback option");
        else if (key == "--switch-demo" && value == "yes") switching = true;
        else if (key == "--seconds") seconds = integer(value);
        else if (key == "--record") record = value;
        else if (key == "--profile") profile = load(value);
        else if (key == "--preset") profile = preset(value);
        else if (key.starts_with("--")) profile.set(key.substr(2), value);
        else throw std::invalid_argument("invalid option");
    }
    if (!route.consent) throw std::invalid_argument("explicit --arm yes required");
    if (seconds < 1 || seconds > 60) throw std::invalid_argument("duration must be 1 to 60 seconds");
    if (switching) {
        if (seconds < 4) throw std::invalid_argument("switch demo requires 4 seconds or more");
        profile = preset("Lift");
    }
    if (!record.empty() && std::filesystem::exists(record)) throw std::invalid_argument("recording already exists");
    profile.validate(true);
    Devices devices;
    std::signal(SIGINT, interrupt);
    std::signal(SIGTERM, interrupt);
    std::cerr << (probe ? "LOOPBACK PROBE" : record.empty() ? "LIVE" : "LIVE RECORDING")
              << " input " << route.input << " -> output " << route.output << '\n';
    Stream stream(route, profile, record.empty() ? 0 : seconds, probe);
    auto& monitor = stream.monitor;
    const auto limit = uint64_t(route.rate) * seconds;
    int stage = 0;
    while (!interrupted && !monitor.done() && monitor.count() < limit) {
        stream.check();
        auto stats = monitor.poll();
        if (switching && stage < 3 && stats.frames >= uint64_t(stage + 1) * route.rate) {
            const std::string_view name = std::array{"Whisper", "Bypass", "Choir"}[stage];
            auto settings = name == "Bypass" ? Controls{.bypass=true} : preset(name).base;
            if (monitor.update(settings)) {
                std::cerr << "queued " << name << " at frame " << stats.frames << '\n';
                ++stage;
            }
        }
        std::cerr << "frames " << stats.frames << "  pitch " << stats.meter.pitch
                  << " Hz  confidence " << stats.meter.confidence << "  host " << stats.hostMs
                  << " ms  misses " << stats.misses << "  dropouts " << stats.dropouts << '\n';
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    stream.stop();
    if (monitor.failed() || !monitor.done()) throw std::runtime_error("stream stopped without completion");
    if (!record.empty()) write(record, monitor.recording());
    const auto stats = monitor.poll();
    const auto roundTrip = probe ? monitor.roundTripMs() : 0;
    std::cout << "{\"mode\":\"device\",\"input\":" << route.input << ",\"output\":" << route.output
              << ",\"rate\":" << route.rate << ",\"block\":" << route.block
              << ",\"frames\":" << stats.frames << ",\"callbacks\":" << stats.callbacks
              << ",\"misses\":" << stats.misses << ",\"dropouts\":" << stats.dropouts
              << ",\"max_callback_us\":" << stats.maxUs << ",\"host_ms\":" << stats.hostMs
              << ",\"delay_frames\":" << (probe ? 0 : monitor.latency());
    if (probe) std::cout << ",\"roundtrip_ms\":" << roundTrip;
    std::cout << "}\n";
    return 0;
}
}

int main(int argc, char** argv) try {
    using namespace dial;
    const std::string_view command = argc > 1 ? argv[1] : "help";
    if (command == "devices" || command == "formats" || command == "monitor" || command == "loopback") return live(argc, argv);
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
