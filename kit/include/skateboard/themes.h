#pragma once
#include "skateboard/slick.h"
#include "skateboard/theme_registry.h"
namespace skateboard {
// Original Skateboard palettes. Every value is a semantic role, in Theme order.
inline constexpr Theme highContrast{
    rgb565(0x000000),rgb565(0x000000),rgb565(0xFFFFFF),rgb565(0xFFFFFF),
    rgb565(0xFFFF00),rgb565(0xDDDDDD),rgb565(0xFFFFFF),rgb565(0xFFFFFF),
    rgb565(0x66FF99),rgb565(0xFFFF00),rgb565(0xFF99AA),
    rgb565(0x000000),rgb565(0xCCCCCC),rgb565(0xFFFF99)
};
inline constexpr Theme light{
    rgb565(0xF5F7FA),rgb565(0xFFFFFF),rgb565(0x5B6470),rgb565(0x17212B),
    rgb565(0x0B4DC4),rgb565(0x4B5563),rgb565(0x000000),rgb565(0x07306E),
    rgb565(0x166534),rgb565(0x804000),rgb565(0xB91C1C),
    rgb565(0xFFFFFF),rgb565(0x5B6573),rgb565(0x7A4A00)
};
inline constexpr Theme amber{
    rgb565(0x130E05),rgb565(0x241A08),rgb565(0x947134),rgb565(0xFFE8B0),
    rgb565(0xFFC14D),rgb565(0xC9AE79),rgb565(0xFFF4D6),rgb565(0xFFE2A0),
    rgb565(0xD3D66E),rgb565(0xFFCD59),rgb565(0xFF9B75),
    rgb565(0x1A1100),rgb565(0xC0A36C),rgb565(0xE8BC63)
};
inline constexpr Theme terminal{
    rgb565(0x07110B),rgb565(0x0D1D13),rgb565(0x4F805A),rgb565(0xBDEBC4),
    rgb565(0x80EE9B),rgb565(0x8DB59A),rgb565(0xE4FFE8),rgb565(0xC3FFD0),
    rgb565(0x8EE7B0),rgb565(0xE8D98A),rgb565(0xFFACA0),
    rgb565(0x07110B),rgb565(0x8EB299),rgb565(0xCECE92)
};
inline constexpr Theme coolBlue{
    rgb565(0x071522),rgb565(0x10263A),rgb565(0x42647E),rgb565(0xD5ECFA),
    rgb565(0x55B8F2),rgb565(0x9CB7C8),rgb565(0xF2FAFF),rgb565(0x8AD3FF),
    rgb565(0x73D5A0),rgb565(0xFFD166),rgb565(0xFF8D8D),
    rgb565(0x071522),rgb565(0x88A5B8),rgb565(0xD6E8F4)
};
inline constexpr Theme neutralGrayscale{
    rgb565(0x101010),rgb565(0x202020),rgb565(0x666666),rgb565(0xEEEEEE),
    rgb565(0xB0B0B0),rgb565(0xAAAAAA),rgb565(0xFFFFFF),rgb565(0xD8D8D8),
    rgb565(0xD0D0D0),rgb565(0xB8B8B8),rgb565(0xE8E8E8),
    rgb565(0x101010),rgb565(0xA0A0A0),rgb565(0xC0C0C0)
};
// Explicit opt-in catalog. Registry itself remains application-owned.
inline constexpr std::array<ThemeEntry,7> bundledThemes{{
    {"slick","Slick",&slick},{"high-contrast","High contrast",&highContrast},
    {"light","Light",&light},{"amber","Amber",&amber},{"terminal","Terminal",&terminal},
    {"cool-blue","Cool blue",&coolBlue},{"neutral-grayscale","Neutral grayscale",&neutralGrayscale}
}};
}
