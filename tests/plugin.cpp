#include <clap/clap.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <stdexcept>
#include <vector>

void check(bool condition, const char* label) {
    if (!condition) throw std::runtime_error(label);
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    check(library, "load");
    auto* entry = static_cast<const clap_plugin_entry_t*>(dlsym(library, "clap_entry"));
    check(entry && entry->init(argv[1]), "init");
    auto* factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    clap_host_t host{};
    host.clap_version = CLAP_VERSION;
    auto* plugin = factory->create_plugin(factory, &host, factory->get_plugin_descriptor(factory, 0)->id);
    check(plugin->init(plugin), "instance");
    auto* params = static_cast<const clap_plugin_params_t*>(plugin->get_extension(plugin, CLAP_EXT_PARAMS));
    auto* state = static_cast<const clap_plugin_state_t*>(plugin->get_extension(plugin, CLAP_EXT_STATE));
    auto* latency = static_cast<const clap_plugin_latency_t*>(plugin->get_extension(plugin, CLAP_EXT_LATENCY));
    check(params->count(plugin) == 15, "parameters");
    check(plugin->activate(plugin, 48000, 1, 256) && plugin->start_processing(plugin), "activate");
    check(latency->get(plugin) == 1024, "latency");
    std::array<float, 256> x{}, y{}, empty{}, right{};
    float* in[] = {x.data(), empty.data()};
    float* out[] = {y.data(), right.data()};
    clap_audio_buffer_t input{}, output{};
    input.data32 = in;
    output.data32 = out;
    input.channel_count = output.channel_count = 2;
    clap_event_param_value_t event{};
    event.header.size = sizeof(event);
    event.header.type = CLAP_EVENT_PARAM_VALUE;
    event.header.time = 64;
    event.param_id = 0;
    event.note_id = event.channel = event.key = -1;
    event.port_index = 0;
    event.value = 4;
    clap_input_events_t events{};
    events.ctx = &event;
    events.size = [](const clap_input_events_t*) -> uint32_t { return 1; };
    events.get = [](const clap_input_events_t* e, uint32_t) -> const clap_event_header_t* {
        return &static_cast<clap_event_param_value_t*>(e->ctx)->header;
    };
    clap_process_t process{};
    process.frames_count = 256;
    process.audio_inputs = &input;
    process.audio_outputs = &output;
    process.audio_inputs_count = process.audio_outputs_count = 1;
    std::vector<float> samples;
    for (int i = 0; i < 100; ++i) {
        process.in_events = i == 0 || i == 64 ? &events : nullptr;
        if (i == 64) { event.param_id = 100; event.value = 1; }
        for (int j = 0; j < 256; ++j) x[j] = .25f * std::sin((i*256+j)*.0288);
        check(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE, "process");
        check(right == empty, "channel isolation");
        samples.insert(samples.end(), y.begin(), y.end());
    }
    int crossings = 0;
    for (int i = 3000; i < 15000; ++i) crossings += samples[i] > 0 && samples[i-1] <= 0;
    check(crossings >= 68 && crossings <= 71, "shift");
    for (int i = 19000; i < 25000; ++i)
        check(std::abs(samples[i] - .25f * std::sin((i-1024)*.0288)) < .00001, "bypass");
    plugin->stop_processing(plugin);
    plugin->reset(plugin);
    plugin->deactivate(plugin);
    for (auto rate : {96000, 192000, 384000, 768000}) {
        check(plugin->activate(plugin, rate, 1, 256), "high rate activation");
        check(latency->get(plugin) == uint32_t(rate / 48000 * 1024), "high rate delay");
        plugin->deactivate(plugin);
    }
    check(plugin->activate(plugin, 1234.5678, 1, 256), "fractional host rate");
    plugin->deactivate(plugin);
    char text[32];
    double parsed;
    check(params->value_to_text(plugin, 100, .01, text, sizeof(text)) &&
          params->text_to_value(plugin, 100, text, &parsed) && parsed == 0, "stepped text");
    std::vector<char> data;
    clap_ostream_t save{&data, [](const clap_ostream_t* stream, const void* bytes, uint64_t size) -> int64_t {
        auto& buffer = *static_cast<std::vector<char>*>(stream->ctx);
        auto* start = static_cast<const char*>(bytes);
        auto n = std::min<uint64_t>(size, 7);
        buffer.insert(buffer.end(), start, start+n);
        return n;
    }};
    check(state->save(plugin, &save), "save");
    event.param_id = 0;
    event.port_index = -1;
    event.value = 2;
    params->flush(plugin, &events, nullptr);
    double changed;
    check(params->get_value(plugin, 0, &changed) && changed == 2, "global parameter");
    event.port_index = 1;
    event.value = 8;
    params->flush(plugin, &events, nullptr);
    check(params->get_value(plugin, 0, &changed) && changed == 2, "reject unknown port");
    size_t pos = 0;
    auto context = std::pair{&data, &pos};
    clap_istream_t load{&context, [](const clap_istream_t* stream, void* bytes, uint64_t size) -> int64_t {
        auto [buffer, offset] = *static_cast<std::pair<std::vector<char>*,size_t*>*>(stream->ctx);
        auto n = std::min<uint64_t>({size, 5, buffer->size() - *offset});
        std::memcpy(bytes, buffer->data()+*offset, n);
        *offset += n;
        return n;
    }};
    double value;
    check(state->load(plugin, &load) && params->get_value(plugin, 0, &value) && value == 4, "restore");
    pos = 0;
    data[0] = 2;
    check(!state->load(plugin, &load), "version");
    plugin->destroy(plugin);
    entry->deinit();
    dlclose(library);
}
