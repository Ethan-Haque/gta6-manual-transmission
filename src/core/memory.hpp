#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace memory {

struct Image {
    std::uintptr_t base{};
    std::uint32_t size{};
    std::uintptr_t text_start{};
    std::uintptr_t text_end{};
};

// Finds the game image (by PE timestamp and size) through the module list, or by walking the
// address space, since the runners map the image themselves.
Image find_game_image(std::uint32_t timestamp, std::uint32_t size);

// Guarded copies; false if any byte is unreadable or unwritable.
bool read(std::uintptr_t address, void* out, std::size_t size) noexcept;
bool write(std::uintptr_t address, const void* in, std::size_t size) noexcept;

template<typename T>
bool read(std::uintptr_t address, T& value) noexcept {
    return address && read(address, &value, sizeof(T));
}

bool executable(std::uintptr_t address) noexcept;

// Unique match of a byte pattern in the image's .text, or 0.
std::uintptr_t find_unique(const Image& image, std::string_view pattern_text);

} // namespace memory
