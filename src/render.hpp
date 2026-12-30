#pragma once
#include "profile.hpp"
#include "wave.hpp"
#include <atomic>

namespace dial {
struct RenderOptions {
    int rate = 0;
    int block = 256;
    const std::atomic<bool>* cancelled = nullptr;
};
Wave render(const Wave& source, const Profile& profile, RenderOptions options = {});
Wave resample(const Wave& source, int rate);
} // namespace dial
