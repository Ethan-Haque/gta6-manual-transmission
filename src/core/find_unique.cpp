#include "core/memory.hpp"

#include "core/fault_guard.hpp"
#include "core/log.hpp"
#include "core/pattern.hpp"

#include <span>

namespace memory {

std::uintptr_t find_unique(const Image& image, std::string_view pattern_text) {
    const auto parsed = pattern::parse(pattern_text);
    if (!parsed || !image.text_start) return 0;
    std::span<const std::uint8_t> text{reinterpret_cast<const std::uint8_t*>(image.text_start),
                                       image.text_end - image.text_start};
    pattern::Matches matches{};
    if (!fault_guard::guarded([&] { matches = pattern::find(text, *parsed, 2); })) return 0;
    if (matches.count != 1) {
        mtlog::writef("Pattern matched %zu times (want 1): %.*s", matches.count,
            static_cast<int>(pattern_text.size()), pattern_text.data());
        return 0;
    }
    return image.text_start + matches.first;
}

} // namespace memory
