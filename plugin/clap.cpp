#include <clap/clap.h>
#include "engine.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace {
using namespace dial;
constexpr float limit = .98f;
constexpr clap_id bypass = 100;
constexpr auto count = parameters.size() + 1;
constexpr const char* features[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_PITCH_SHIFTER,
    CLAP_PLUGIN_FEATURE_STEREO, nullptr};
constexpr clap_plugin_descriptor_t description{CLAP_VERSION, "io.github.aneesh495.timbredial",
    "Timbre Dial", "Aneesh Krishna", "https://github.com/Aneesh495/timbre-dial", "", "",
    "0.1.0", "Independent pitch and formants", features};

struct Instance {
    const clap_host_t* host;
    clap_plugin_t plugin{};
    std::array<std::unique_ptr<Engine>, 2> channels;
    std::array<std::atomic<float>, count> values{};
    std::atomic<uint32_t> latency{0};
    uint32_t maximum = 0;
    explicit Instance(const clap_host_t* h) : host(h) {
        Controls initial;
        for (size_t i = 0; i < parameters.size(); ++i) values[i] = initial.*parameters[i].value;
    }
    Controls settings() const {
        Controls c;
        for (size_t i = 0; i < parameters.size(); ++i) c.*parameters[i].value = values[i].load();
        c.bypass = values.back().load() > .5;
        return c;
    }
};
static_assert(std::atomic<float>::is_always_lock_free);
Instance& self(const clap_plugin_t* plugin) { return *static_cast<Instance*>(plugin->plugin_data); }

bool valid(clap_id id, double value) {
    if (id == bypass) return value == 0 || value == 1;
    return id < parameters.size() && value >= parameters[id].low && value <= parameters[id].high;
}
void event(Instance& unit, const clap_event_header_t* header) {
    if (!header || header->space_id != CLAP_CORE_EVENT_SPACE_ID ||
        header->type != CLAP_EVENT_PARAM_VALUE || header->size < sizeof(clap_event_param_value_t)) return;
    const auto& param = *reinterpret_cast<const clap_event_param_value_t*>(header);
    // The CLAP reference host marks global changes with port zero.
    // This effect has one audio port and no per-note modulation.
    if (param.note_id != -1 || param.channel != -1 || param.key != -1 ||
        (param.port_index != -1 && param.port_index != 0)) return;
    if (valid(param.param_id, param.value))
        unit.values[param.param_id == bypass ? count - 1 : param.param_id] = param.value;
}

const clap_plugin_audio_ports_t ports{
    [](const clap_plugin_t*, bool) -> uint32_t { return 1; },
    [](const clap_plugin_t*, uint32_t index, bool input, clap_audio_port_info_t* info) {
        if (index) return false;
        *info = {};
        info->flags = CLAP_AUDIO_PORT_IS_MAIN;
        info->channel_count = 2;
        info->port_type = CLAP_PORT_STEREO;
        std::strcpy(info->name, input ? "Voice" : "Processed");
        return true;
    }
};

const clap_plugin_params_t params{
    [](const clap_plugin_t*) -> uint32_t { return count; },
    [](const clap_plugin_t*, uint32_t index, clap_param_info_t* info) {
        if (index >= count) return false;
        *info = {};
        info->flags = CLAP_PARAM_IS_AUTOMATABLE;
        if (index == count - 1) {
            info->flags |= CLAP_PARAM_IS_BYPASS | CLAP_PARAM_IS_STEPPED;
            info->id = bypass;
            info->max_value = 1;
            std::strcpy(info->name, "Bypass");
        } else {
            const auto& p = parameters[index];
            info->id = index;
            info->min_value = p.low;
            info->max_value = p.high;
            info->default_value = Controls{}.*p.value;
            std::memcpy(info->name, p.name.data(), p.name.size());
        }
        return true;
    },
    [](const clap_plugin_t* plugin, clap_id id, double* value) {
        if (id >= parameters.size() && id != bypass) return false;
        *value = self(plugin).values[id == bypass ? count - 1 : id].load();
        return true;
    },
    [](const clap_plugin_t*, clap_id id, double value, char* text, uint32_t size) {
        if (id == bypass && value >= 0 && value <= 1) value = std::round(value);
        if (!valid(id, value)) return false;
        int n = std::snprintf(text, size, "%.6f", value);
        return n >= 0 && uint32_t(n) < size;
    },
    [](const clap_plugin_t*, clap_id id, const char* text, double* value) {
        char* end;
        double result = std::strtod(text, &end);
        if (end == text || *end || !valid(id, result)) return false;
        *value = result;
        return true;
    },
    [](const clap_plugin_t* plugin, const clap_input_events_t* in, const clap_output_events_t*) {
        for (uint32_t i = 0; i < in->size(in); ++i) event(self(plugin), in->get(in, i));
    }
};

const clap_plugin_latency_t latency{
    [](const clap_plugin_t* plugin) { return self(plugin).latency.load(); }
};

// State is fixed-width little-endian on the targets supported by this build.
struct State {
    uint32_t version = 1;
    std::array<float, count> values{};
};
const clap_plugin_state_t state{
    [](const clap_plugin_t* plugin, const clap_ostream_t* out) {
        State data;
        for (size_t i = 0; i < count; ++i) data.values[i] = self(plugin).values[i].load();
        size_t pos = 0;
        while (pos < sizeof(data)) {
            auto n = out->write(out, reinterpret_cast<const char*>(&data) + pos, sizeof(data) - pos);
            if (n <= 0 || size_t(n) > sizeof(data) - pos) return false;
            pos += n;
        }
        return true;
    },
    [](const clap_plugin_t* plugin, const clap_istream_t* in) {
        State data;
        size_t pos = 0;
        while (pos < sizeof(data)) {
            auto n = in->read(in, reinterpret_cast<char*>(&data) + pos, sizeof(data) - pos);
            if (n <= 0 || size_t(n) > sizeof(data) - pos) return false;
            pos += n;
        }
        if (data.version != 1) return false;
        for (size_t i = 0; i < count; ++i)
            if (!valid(i == count - 1 ? bypass : i, data.values[i])) return false;
        auto& unit = self(plugin);
        for (size_t i = 0; i < count; ++i) unit.values[i] = data.values[i];
        if (unit.host->get_extension) {
            auto* ext = static_cast<const clap_host_params_t*>(unit.host->get_extension(unit.host, CLAP_EXT_PARAMS));
            if (ext) ext->rescan(unit.host, CLAP_PARAM_RESCAN_VALUES);
        }
        return true;
    }
};

clap_process_status process(const clap_plugin_t* plugin, const clap_process_t* input) {
    auto& unit = self(plugin);
    if (!unit.channels[0] || input->frames_count > unit.maximum || input->audio_inputs_count != 1 ||
        input->audio_outputs_count != 1 || input->audio_inputs->channel_count != 2 ||
        input->audio_outputs->channel_count != 2 || !input->audio_inputs->data32 ||
        !input->audio_outputs->data32) return CLAP_PROCESS_ERROR;
    auto* events = input->in_events;
    const uint32_t n = events ? events->size(events) : 0;
    uint32_t index = 0;
    auto controls = unit.settings();
    for (uint32_t i = 0; i < input->frames_count; ++i) {
        while (index < n) {
            const auto* header = events->get(events, index);
            if (header && header->time > i) break;
            event(unit, header);
            controls = unit.settings();
            ++index;
        }
        for (int ch = 0; ch < 2; ++ch) {
            const float x = input->audio_inputs->data32[ch][i];
            const float sample = std::isfinite(x) ? std::clamp(x, -1.f, 1.f) : 0;
            input->audio_outputs->data32[ch][i] = std::clamp(unit.channels[ch]->process(sample, controls), -limit, limit);
        }
    }
    input->audio_outputs->constant_mask = 0;
    return CLAP_PROCESS_CONTINUE;
}

const clap_plugin_factory_t factory{
    [](const clap_plugin_factory_t*) -> uint32_t { return 1; },
    [](const clap_plugin_factory_t*, uint32_t index) -> const clap_plugin_descriptor_t* {
        return index ? nullptr : &description;
    },
    [](const clap_plugin_factory_t*, const clap_host_t* host, const char* id) -> const clap_plugin_t* {
        if (!host || !clap_version_is_compatible(host->clap_version) || std::strcmp(id, description.id)) return nullptr;
        auto* instance = new (std::nothrow) Instance(host);
        if (!instance) return nullptr;
        instance->plugin = {
            &description, instance, [](const clap_plugin_t*) { return true; },
            [](const clap_plugin_t* p) { delete &self(p); },
            [](const clap_plugin_t* p, double rate, uint32_t, uint32_t max) {
                if (!(rate >= 1000 && rate <= 768000) || !max) return false;
                auto& unit = self(p);
                try {
                    for (auto& engine : unit.channels) engine = std::make_unique<Engine>(rate);
                } catch (...) {
                    for (auto& engine : unit.channels) engine.reset();
                    return false;
                }
                unit.maximum = max;
                const auto old = unit.latency.exchange(unit.channels[0]->latency());
                if (old != unit.latency && unit.host->get_extension) {
                    auto* ext = static_cast<const clap_host_latency_t*>(unit.host->get_extension(unit.host, CLAP_EXT_LATENCY));
                    if (ext) ext->changed(unit.host);
                }
                return true;
            },
            [](const clap_plugin_t* p) { for (auto& engine : self(p).channels) engine.reset(); },
            [](const clap_plugin_t* p) { return bool(self(p).channels[0]); },
            [](const clap_plugin_t*) {},
            [](const clap_plugin_t* p) { for (auto& engine : self(p).channels) engine->reset(); },
            process,
            [](const clap_plugin_t*, const char* name) -> const void* {
                if (!std::strcmp(name, CLAP_EXT_PARAMS)) return &params;
                if (!std::strcmp(name, CLAP_EXT_AUDIO_PORTS)) return &ports;
                if (!std::strcmp(name, CLAP_EXT_LATENCY)) return &latency;
                if (!std::strcmp(name, CLAP_EXT_STATE)) return &state;
                return nullptr;
            },
            [](const clap_plugin_t*) {}
        };
        return &instance->plugin;
    }
};
}

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry{
    CLAP_VERSION, [](const char*) { return true; }, []() {},
    [](const char* id) -> const void* { return !std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? &factory : nullptr; }
};
