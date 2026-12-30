#pragma once
#include <array>
#include <filesystem>
#include <string_view>
#include <vector>

namespace dial {
struct Controls {
    float pitch = 0, formant = 0, resonance = 0, breath = 0, robot = 0;
    float harmony = 0, interval = 7, doubling = 0, drive = 0, mix = 1;
    float gate = -80, deess = 0, transient = .65f, gain = 0;
    bool bypass = false, granular = false;
    bool operator==(const Controls&) const = default;
};
struct Parameter {
    std::string_view name;
    float Controls::*value;
    float low, high;
};
inline constexpr std::array parameters{
    Parameter{"pitch", &Controls::pitch, -12, 12},
    Parameter{"formant", &Controls::formant, -9, 9},
    Parameter{"resonance", &Controls::resonance, -12, 12},
    Parameter{"breath", &Controls::breath, 0, 1},
    Parameter{"robot", &Controls::robot, 0, 1},
    Parameter{"harmony", &Controls::harmony, 0, 1},
    Parameter{"interval", &Controls::interval, -12, 12},
    Parameter{"double", &Controls::doubling, 0, 1},
    Parameter{"drive", &Controls::drive, 0, 1},
    Parameter{"mix", &Controls::mix, 0, 1},
    Parameter{"gate", &Controls::gate, -80, -20},
    Parameter{"deess", &Controls::deess, 0, 1},
    Parameter{"transient", &Controls::transient, 0, 1},
    Parameter{"gain", &Controls::gain, -24, 6}
};
struct Preset {
    std::string_view name;
    Controls controls;
};
inline constexpr std::array presets{
    Preset{"Clear", {}},
    Preset{"Copper", {.pitch=-3, .formant=-2, .resonance=3, .drive=.22f, .deess=.3f}},
    Preset{"Glass", {.pitch=5, .formant=2, .breath=.14f, .deess=.4f}},
    Preset{"Whisper", {.breath=1, .gate=-65, .deess=.45f}},
    Preset{"Circuit", {.robot=1, .drive=.25f, .gain=-3}},
    Preset{"Choir", {.harmony=.55f, .interval=7, .doubling=.65f, .gain=-3}},
    Preset{"Lift", {.pitch=4}},
    Preset{"Grains", {.pitch=4, .granular=true}}
};
struct Point { double seconds; float value; };
struct Profile {
    Controls base;
    double tempo = 1;
    std::array<std::vector<Point>, parameters.size()> lanes;
    Controls at(double seconds) const;
    void set(std::string_view key, std::string_view value);
    void add(std::string_view key, double seconds, float value);
    void validate(bool live = false) const;
};
Profile preset(std::string_view name);
Profile load(const std::filesystem::path& path);
void save(const Profile& profile, const std::filesystem::path& path);
} // namespace dial
