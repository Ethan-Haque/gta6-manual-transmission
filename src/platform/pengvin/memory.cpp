#include "core/memory.hpp"

#include "core/log.hpp"
#include "platform/pengvin/host.hpp"

#include <cstring>

namespace memory {
namespace {

// The few fields of a PE file that are needed.
constexpr std::uintptr_t kPeOffset = 0x3C;
constexpr std::uint32_t kSectionCount = 0x06, kTimestamp = 0x08, kOptionalSize = 0x14, kOptional = 0x18;
constexpr std::uint32_t kSizeOfImage = 0x38; // in the optional header
constexpr std::uint32_t kSectionSize = 0x28, kVirtualSize = 0x08, kVirtualAddress = 0x0C;

} // namespace

// PengVIn says where the game is; its headers are checked all the same.
Image find_game_image(std::uint32_t timestamp, std::uint32_t size) {
    Image image;
    const auto base = pengvin::host().title_base;
    std::uint16_t magic{}, sections{}, optional{};
    std::uint32_t pe{}, signature{}, stamp{}, image_size{};
    if (!read(base, magic) || magic != 0x5A4D || !read(base + kPeOffset, pe) || pe > 0xF00 ||
        !read(base + pe, signature) || signature != 0x4550 || !read(base + pe + kTimestamp, stamp) || stamp != timestamp ||
        !read(base + pe + kSectionCount, sections) || !read(base + pe + kOptionalSize, optional) ||
        !read(base + pe + kOptional + kSizeOfImage, image_size) || image_size != size) return image;
    image.base = base;
    image.size = size;
    for (std::uint32_t i = 0; i < sections; ++i) {
        const auto section = base + pe + kOptional + optional + i * kSectionSize;
        char name[8]{};
        std::uint32_t length{}, address{};
        if (!read(section, name, sizeof(name)) || std::memcmp(name, ".text", 5) != 0) continue;
        if (!read(section + kVirtualSize, length) || !read(section + kVirtualAddress, address) ||
            address >= size || length > size - address) break;
        image.text_start = base + address;
        image.text_end = image.text_start + length;
        break;
    }
    return image;
}

bool read(std::uintptr_t address, void* out, std::size_t size) noexcept {
    return address && pengvin::host().memory.read(address, static_cast<std::uint8_t*>(out), size);
}

bool write(std::uintptr_t address, const void* in, std::size_t size) noexcept {
    return address && pengvin::host().memory.write(address, static_cast<const std::uint8_t*>(in), size);
}

// The host does not tell what may be executed. Every call into such an address is guarded, so readable will do.
bool executable(std::uintptr_t address) noexcept {
    return address && pengvin::host().memory.is_readable(address, 1);
}

} // namespace memory
