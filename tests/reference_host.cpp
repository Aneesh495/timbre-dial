// Test driver for free-audio/clap-host. The host owns plugin loading,
// parameter queues, activation and process calls. No device is opened.
#include "application.hh"
#include "plugin-host.hh"
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <thread>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    QString path(argv[1]);
    int args = 1;
    Application app(args, argv);
    auto& host = app.engine()->pluginHost();
    if (!app.engine()->loadPlugin(path, 0) || host.params().size() != 15) return 3;

    constexpr int block = 256;
    std::array<float, block> left{}, right{}, y{}, z{};
    float* input[] = {left.data(), right.data()};
    float* output[] = {y.data(), z.data()};
    host.setPorts(2, input, 2, output);
    host.activate(48000, block);
    host.setParamValueByHost(*host.params().at(0), 4);
    std::vector<float> audio;
    auto render = [&](int blocks) {
        std::thread worker([&] {
            for (int b = 0; b < blocks; ++b) {
                for (int i = 0; i < block; ++i)
                    left[i] = .2f * std::sin(2 * std::numbers::pi * 220 * (audio.size() + i) / 48000);
                host.processBegin(block);
                host.process();
                host.processEnd(block);
                audio.insert(audio.end(), y.begin(), y.end());
                for (float r : z) if (r != 0) std::terminate();
            }
        });
        worker.join();
    };
    render(100);
    host.setParamValueByHost(*host.params().at(100), 1);
    render(100);
    std::jthread tail([&](std::stop_token stop) {
        while (!stop.stop_requested()) {
            host.processBegin(block);
            host.process();
            host.processEnd(block);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
    host.deactivate();
    tail.request_stop();
    tail.join();
    int crossings = 0;
    for (int i = 4000; i < 24000; ++i)
        crossings += audio[i-1] <= 0 && audio[i] > 0;
    double error = 0;
    for (int i = 30000; i < 51000; ++i) {
        float dry = .2f * std::sin(2 * std::numbers::pi * 220 * (i - 1024) / 48000);
        error = std::max(error, double(std::abs(audio[i] - dry)));
    }
    double measured = crossings * 48000. / 20000;
    std::cout << "CLAP reference host: " << audio.size() << " frames, " << measured
              << " Hz, bypass error " << error << ", silent right channel" << std::endl;
    return std::abs(measured - 220 * std::exp2(4. / 12)) < 3 && error < .00001 ? 0 : 4;
}
