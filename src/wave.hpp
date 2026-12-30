#pragma once
#include <filesystem>
#include <vector>
#include <functional>

namespace dial {
struct Wave {
    int rate = 48000;
    int channels = 1;
    std::vector<float> samples;
    size_t frames() const { return samples.size() / channels; }
};
Wave read(const std::filesystem::path& path);
void publish(const std::filesystem::path& path, const std::function<void(std::ostream&)>& render);
void write(const std::filesystem::path& path, const Wave& audio);
Wave demo();
} // namespace dial
