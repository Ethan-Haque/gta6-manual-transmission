#include "core/platform.hpp"

#include "hud/free_fonts.hpp"

// The fonts are part of the library, so that it works as a single file in PengVIn's mods folder.
// MT_FONTS is the folder assets/fonts; the build fails if a font is missing there.
#define MT_EMBED(symbol, file)                                    \
    asm(".pushsection .rodata\n"                                  \
        ".balign 16\n"                                            \
        ".local " #symbol "_begin, " #symbol "_end\n"             \
        #symbol "_begin: .incbin \"" MT_FONTS "/" file "\"\n"     \
        #symbol "_end:\n"                                         \
        ".popsection\n");                                         \
    extern "C" __attribute__((visibility("hidden"))) const unsigned char symbol##_begin[], symbol##_end[]

MT_EMBED(mt_font_regular, "Barlow-Regular.ttf");
MT_EMBED(mt_font_semibold, "Barlow-SemiBold.ttf");
MT_EMBED(mt_font_condensed, "BarlowSemiCondensed-Medium.ttf");

namespace platform {

Font font(const char* file) {
    const std::string_view name = theme::free_font(file);
    if (name == "Barlow-Regular.ttf") return {{}, {mt_font_regular_begin, mt_font_regular_end}};
    if (name == "Barlow-SemiBold.ttf") return {{}, {mt_font_semibold_begin, mt_font_semibold_end}};
    if (name == "BarlowSemiCondensed-Medium.ttf") return {{}, {mt_font_condensed_begin, mt_font_condensed_end}};
    return {};
}

} // namespace platform
