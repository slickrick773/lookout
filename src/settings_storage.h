#pragma once

#include "settings_app.h"
#include <cstddef>
#include <cstring>

namespace lookout::settings_storage {

inline constexpr uint8_t layout = 18;
using Values = SettingsApp::Values;
struct Saved {
    uint8_t layout;
    Values values;
};

// Layout 3 ended after NODES, layout 4 after the bridge's app, layout 5 after REC CAPTURE and
// layout 6 after the two families of alert (before the scan had a setting).
// Each is a prefix of the next. Layouts 8 and 9 have layout 7's bytes. 8 put the themes in
// their new order and 9 the scan paces: from an older one each is looked up. Layout 10 adds the
// crew's themes, 11 the time zone and 12 a second byte of crew's themes. Layout 13 adds SCAN PLAN's CUSTOM,
// two bytes, and its plans are in a new order: from 9 to 12 each is looked up. Layout 14 adds SHARE POSITION,
// layout 15 TAKE ALL, layout 16 SKIMMER SEARCH, layout 17 MAPPED ALPR (named MAPPED READERS then), layout 18 MAPPED CITY CAMS.
inline constexpr std::size_t previousSize = 1 + offsetof(Values, bridgeApp);
inline constexpr std::size_t layout4Size = 1 + offsetof(Values, captureWithRec);
inline constexpr std::size_t layout5Size = 1 + offsetof(Values, toys);
inline constexpr std::size_t layout6Size = 1 + offsetof(Values, wifiDwell);
inline constexpr std::size_t layout9Size = 1 + offsetof(Values, crew);
inline constexpr std::size_t layout10Size = 1 + offsetof(Values, zone);
inline constexpr std::size_t layout11Size = 1 + offsetof(Values, crewMore);
inline constexpr std::size_t layout12Size = 1 + offsetof(Values, scanCustom);
inline constexpr std::size_t layout13Size = 1 + offsetof(Values, sharePosition);
inline constexpr std::size_t layout14Size = 1 + offsetof(Values, takeAll);
inline constexpr std::size_t layout15Size = 1 + offsetof(Values, skimmers);
inline constexpr std::size_t layout16Size = 1 + offsetof(Values, mappedReaders);
inline constexpr std::size_t layout17Size = 1 + offsetof(Values, mappedCityCams);
static_assert(previousSize == 18 && layout4Size == 19 && layout5Size == 20 && layout6Size == 22 && alignof(Values) == 1 &&
              layout9Size == 23 && layout10Size == 24 && layout11Size == 25 && layout12Size == 26 && layout13Size == 28 && layout14Size == 29 && layout15Size == 30 && layout16Size == 31 && layout17Size == 32 && sizeof(Saved) == layout17Size + 1);

inline bool decode(const void* bytes, std::size_t size, Values& values) {
    if (!size) return false;
    const auto* data = static_cast<const uint8_t*>(bytes);
    if ((data[0] != layout || size != sizeof(Saved)) &&
        (data[0] != 17 || size != layout17Size) &&
        (data[0] != 16 || size != layout16Size) &&
        (data[0] != 15 || size != layout15Size) &&
        (data[0] != 14 || size != layout14Size) &&
        (data[0] != 13 || size != layout13Size) &&
        (data[0] != 12 || size != layout12Size) &&
        (data[0] != 11 || size != layout11Size) &&
        (data[0] != 10 || size != layout10Size) &&
        ((data[0] != 7 && data[0] != 8 && data[0] != 9) || size != layout9Size) &&
        (data[0] != 6 || size != layout6Size) &&
        (data[0] != 5 || size != layout5Size) &&
        (data[0] != 4 || size != layout4Size) &&
        (data[0] != 3 || size != previousSize)) return false;

    // The switches are a byte each, and only 0 and 1 are a switch. Anything else in one is damage, and the
    // switch goes back to what a new board has: read as on, a damaged record switched on the phone link, the
    // nodes, taking every node, recording by itself, the capture file and saying where it is, all of which a new
    // board has off.
    uint8_t raw[sizeof(Values)], factory[sizeof(Values)];
    {
        const Values fresh{};
        std::memcpy(factory, static_cast<const void*>(&fresh), sizeof factory);
        std::memcpy(raw, static_cast<const void*>(&fresh), sizeof raw);
        std::memcpy(raw, data + 1, size - 1);
        static constexpr std::size_t switches[] = {
            offsetof(Values, portrait), offsetof(Values, sound), offsetof(Values, cameras), offsetof(Values, trackers),
            offsetof(Values, droneId), offsetof(Values, vehicles), offsetof(Values, keyClick), offsetof(Values, listenOnly),
            offsetof(Values, autoRec), offsetof(Values, bridge), offsetof(Values, nodes), offsetof(Values, captureWithRec),
            offsetof(Values, toys), offsetof(Values, gear), offsetof(Values, scanLongStay), offsetof(Values, sharePosition),
            offsetof(Values, takeAll), offsetof(Values, skimmers), offsetof(Values, mappedReaders), offsetof(Values, mappedCityCams)};
        for (const std::size_t at : switches) if (raw[at] > 1) raw[at] = factory[at];
    }
    Values restored{};
    std::memcpy(static_cast<void*>(&restored), raw, sizeof raw);
    if (data[0] < 8) restored.theme = themeFromLayout7(restored.theme);
    if (data[0] == 7) restored.wifiDwell = wifidwell::fromLayout7(restored.wifiDwell);
    if (data[0] == 8) restored.wifiDwell = wifidwell::fromLayout8(restored.wifiDwell);
    if (data[0] >= 9 && data[0] <= 12) restored.wifiDwell = wifidwell::fromLayout12(restored.wifiDwell);
    SettingsApp::repair(restored);        // After the old layouts are moved: their numbers are places in the old lists.
    values = restored;
    return true;
}

} // namespace lookout::settings_storage
