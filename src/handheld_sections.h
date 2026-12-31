#pragma once
#include "skateboard/frame.h"
#include "skateboard/instruments.h"
#include <array>

// The three symbols at the right of every handheld page's header: position,
// card, battery. Every page reads them from here, so they are the same on all
// of them. They start as the mock's three green symbols; a product that knows
// better writes what its board reports (LookoutApp::power does).
namespace lookout::handheld {
// Two that are there only while switched on (radio nodes, the phone bridge), then position, card, battery.
using HeaderSymbols=std::array<skateboard::StatusItem,5>;
inline HeaderSymbols mockHeaderSymbols() {
    const auto none=skateboard::Glyph::None;
    return {{{},{},
             {none,nullptr,skateboard::Role::Success,skateboard::Symbol::Position},
             {none,nullptr,skateboard::Role::Success,skateboard::Symbol::Card},
             {none,nullptr,skateboard::Role::Success,skateboard::Symbol::Battery,72}}};
}
inline HeaderSymbols& headerSymbols() {static HeaderSymbols symbols=mockHeaderSymbols();return symbols;}
}

// The names a page is reached by: the home sections, the action of each one's tile, and the places inside a section
// that another page can lead to. The pages themselves are the *_app.h files beside this one.
namespace lookout::handheld {

enum Section : skateboard::ItemId { Wifi = 1, Ble, Wardrive, Alerts, Zigbee, Files, Settings, Status };

// Tile actions for the home menu, one per section, in menu order.
constexpr skateboard::Action sectionActionBase = 10;
constexpr skateboard::Action actionFor(Section section) {
    return static_cast<skateboard::Action>(sectionActionBase + section - 1);
}

// The home menu. Figures are left empty here; a product fills them with live
// values (a count, a state word) when it builds its MenuModel.
inline constexpr std::array<skateboard::MenuTile, 8> sections{{
    {Wifi, "WIFI", actionFor(Wifi)},
    {Ble, "BLE", actionFor(Ble)},
    {Wardrive, "WARDRIVE", actionFor(Wardrive)},
    {Alerts, "ALERTS", actionFor(Alerts)},
    {Zigbee, "ZIGBEE", actionFor(Zigbee)},
    {Files, "FILES", actionFor(Files)},
    {Settings, "SETTINGS", actionFor(Settings)},
    {Status, "STATUS", actionFor(Status)},
}};

// Where a navigate intent can land inside a section: the target half of
// skateboard::navigateTo(section, target). 0 is always the section's first page.
namespace target {
constexpr uint16_t filesFolder = 1;        // FILES: add the folder's position.
constexpr uint16_t settingsUpdate = 1, settingsChameleon = 2, settingsTouch = 3;
constexpr uint16_t alertsHunt = 1;         // ALERTS: add the alert's position.
constexpr uint16_t activeRun = 1;          // WIFI or BLE: the tool run, or its result.
constexpr uint16_t wifiNetworks = 2;       // WIFI: the networks list.
constexpr uint16_t bleDevices = 3;         // BLE: the devices list.
}

} // namespace lookout::handheld
