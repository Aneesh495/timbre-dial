#pragma once
#include <filesystem>
#include <vector>

namespace dial {
struct Wave {
    int rate = 48000;
    int channels = 1;
    std::vector<float> samples;
    size_t frames() const { return samples.size() / channels; }
};
Wave read(const std::filesystem::path& path);
void write(const std::filesystem::path& path, const Wave& audio);
Wave demo();
} // namespace dial
