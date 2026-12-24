#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// Colours for an HDR10 frame: sRGB (0xAABBGGRR) to BT.2020 with the PQ curve, white at `nits`.
namespace hdr {

inline float linear(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }

inline float pq(float nits) {
    const float y = std::pow(std::clamp(nits / 10000.0f, 0.0f, 1.0f), 0.1593017578f);
    return std::pow((0.8359375f + 18.8515625f * y) / (1.0f + 18.6875f * y), 78.84375f);
}

inline std::uint32_t convert(std::uint32_t color, float nits) {
    const float r = linear(static_cast<float>(color & 0xFF) / 255.0f);
    const float g = linear(static_cast<float>((color >> 8) & 0xFF) / 255.0f);
    const float b = linear(static_cast<float>((color >> 16) & 0xFF) / 255.0f);
    const auto channel = [nits](float v) { return static_cast<std::uint32_t>(std::lround(pq(v * nits) * 255.0f)); };
    return channel(0.6274f * r + 0.3293f * g + 0.0433f * b) | channel(0.0691f * r + 0.9195f * g + 0.0114f * b) << 8 |
        channel(0.0164f * r + 0.0880f * g + 0.8956f * b) << 16 | (color & 0xFF000000);
}

} // namespace hdr
