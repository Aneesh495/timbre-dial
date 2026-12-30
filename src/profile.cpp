#include "profile.hpp"
#include "wave.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace dial {
namespace {
double number(std::string_view value) {
    double x;
    auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), x);
    if (error != std::errc{} || end != value.data() + value.size() || !std::isfinite(x))
        throw std::invalid_argument("invalid finite number");
    return x;
}
size_t index(std::string_view key) {
    for (size_t i = 0; i < parameters.size(); ++i)
        if (parameters[i].name == key) return i;
    throw std::invalid_argument("unknown control " + std::string(key));
}
void check(const Parameter& param, float value) {
    if (!(value >= param.low && value <= param.high))
        throw std::invalid_argument("out of range: " + std::string(param.name));
}
}

Profile preset(std::string_view name) {
    for (const auto& p : presets) if (p.name == name) {
        Profile result;
        result.base = p.controls;
        return result;
    }
    throw std::invalid_argument("unknown preset " + std::string(name));
}

void Profile::set(std::string_view key, std::string_view value) {
    if (key == "tempo") {
        double v = number(value);
        if (v < .5 || v > 2) throw std::invalid_argument("tempo must be 0.5 to 2");
        tempo = v;
    } else if (key == "bypass" || key == "granular") {
        if (value != "0" && value != "1") throw std::invalid_argument("expected 0 or 1");
        (key == "bypass" ? base.bypass : base.granular) = value == "1";
    } else {
        const auto& parameter = parameters[index(key)];
        float x = number(value);
        check(parameter, x);
        base.*parameter.value = x;
    }
}

void Profile::add(std::string_view key, double seconds, float value) {
    const auto i = index(key);
    auto& lane = lanes[i];
    check(parameters[i], value);
    if (!(seconds >= 0 && seconds <= 7200) || lane.size() >= 1024 ||
        (!lane.empty() && lane.back().seconds >= seconds))
        throw std::invalid_argument("lane times must strictly increase from 0 to 7200 s");
    lane.push_back({seconds, value});
}

Controls Profile::at(double seconds) const {
    Controls result = base;
    for (size_t i = 0; i < lanes.size(); ++i) {
        const auto& lane = lanes[i];
        if (lane.empty() || seconds < lane.front().seconds) continue;
        auto upper = std::upper_bound(lane.begin(), lane.end(), seconds,
            [](double t, Point point) { return t < point.seconds; });
        const Point a = upper[-1];
        const float value = upper == lane.end() ? a.value :
            std::lerp(a.value, upper->value, (seconds - a.seconds) / (upper->seconds - a.seconds));
        result.*parameters[i].value = value;
    }
    return result;
}

void Profile::validate(bool live) const {
    if (!(tempo >= .5 && tempo <= 2) || (live && tempo != 1))
        throw std::invalid_argument("live tempo must be 1, file tempo must be 0.5 to 2");
    for (const auto& p : parameters) check(p, base.*p.value);
    if (base.granular && (tempo != 1 || base.formant || base.robot || base.breath ||
        base.harmony || base.doubling || !lanes[index("formant")].empty() ||
        !lanes[index("robot")].empty() || !lanes[index("breath")].empty() ||
        !lanes[index("harmony")].empty() || !lanes[index("double")].empty()))
        throw std::invalid_argument("granular comparator supports pitch and post effects at unit tempo");
}

Profile load(const std::filesystem::path& path) {
    if (std::filesystem::file_size(path) > 1048576) throw std::invalid_argument("profile too large");
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in, line) || line != "timbre 1")
        throw std::invalid_argument("expected profile header timbre 1");
    Profile result;
    std::vector<std::string> keys;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream row(line);
        std::string key, value, time, extra;
        if (!(row >> key >> value)) throw std::invalid_argument("incomplete profile row");
        if (key == "at") {
            key = value;
            if (!(row >> time >> value)) throw std::invalid_argument("expected at control seconds value");
            result.add(key, number(time), number(value));
        } else {
            if (std::find(keys.begin(), keys.end(), key) != keys.end())
                throw std::invalid_argument("duplicate control " + key);
            keys.push_back(key);
            result.set(key, value);
        }
        if (row >> extra) throw std::invalid_argument("unexpected profile field");
    }
    if (!in.eof()) throw std::runtime_error("profile read failed");
    result.validate();
    return result;
}

void save(const Profile& profile, const std::filesystem::path& path) {
    profile.validate();
    publish(path, [&](std::ostream& out) {
        out << std::setprecision(17) << "timbre 1\ntempo " << profile.tempo
            << "\nbypass " << profile.base.bypass << "\ngranular " << profile.base.granular << '\n';
        for (size_t i = 0; i < parameters.size(); ++i) {
            const auto& p = parameters[i];
            out << p.name << ' ' << profile.base.*p.value << '\n';
            for (const auto& point : profile.lanes[i])
                out << "at " << p.name << ' ' << point.seconds << ' ' << point.value << '\n';
        }
    });
}
} // namespace dial
