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

// Menu scaffold for the reference handheld: the eight home sections and, as
// TODO entries, the pages and items each one is meant to hold.
//
// This file is a map, not an implementation. The section table below is real
// and can feed a MenuScreen today; everything under a TODO is still to be
// built or joined in from another example. Each TODO names the Skateboard
// page that would show it, so the list doubles as a work plan.
//
// Source: the feature inventory and the structure agreed on
// 2026-11-11. Plain names only. Add-on radio modules that are not on the
// board (nRF24, sub-GHz) are deliberately left out.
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

// Always on screen, around every section (FrameScreen):
// TODO header symbol: position fix (Symbol::Position), colour by fix state        [built]
// TODO header symbol: storage card (Symbol::Card), colour by card state      [built]
// TODO header symbol: battery (Symbol::Battery) with charge level            [built]
// TODO header symbol: recording in progress                                  [new symbol]
// TODO header symbol: phone bridge linked                                    [new symbol]
// TODO footer: name of whatever is running, elapsed time, STOP from any page [built in the kit example]
// TODO alert banner over any page, tap to open the alert                     [BannerScreen, built]

// 1. WIFI: recon plus active tools. Tabs RECON and ACTIVE (frame tabs).
// RECON
// TODO NETWORKS: scrolling list (name, signal, security) -> detail            [ListScreen + scrolling DetailScreen]
// TODO   detail fields: full name, BSSID, vendor, security, band, channel,
//        width, signal, first seen, last seen, times seen
// TODO   detail tab CLIENTS: devices seen with this network                   [frame tab + ListScreen]
// TODO   signal history graph for one network                                 [LineHistoryScreen]
// TODO CLIENTS: scrolling list of stations -> detail                          [ListScreen]
// TODO PROBES: scrolling list (device, name asked for, signal, seen) ->
//        every name that device asked for                                     [ListScreen + DetailScreen]
// TODO CHANNEL ANALYZER: activity per channel, 2.4 and 5 GHz                  [BarChartScreen]
// TODO WATERFALL: channel activity over time                                  [WaterfallScreen, needs a larger grid]
// TODO CAPTURE: start / stop, packets, size, file name                        [OperationScreen]
// TODO search and sort for the lists                                          [needs text entry]
// ACTIVE
// TODO one flow shared by every active tool: pick a target -> confirm ->
//        running with STOP -> result                                          [ListScreen + DialogScreen + OperationScreen]
// TODO tool list: names and availability supplied by the product              [ListScreen]

// 2. BLE: recon plus active tools. Tabs RECON and ACTIVE.
// RECON
// TODO DEVICES: scrolling list (name, signal, type) -> detail                 [ListScreen + scrolling DetailScreen]
// TODO   detail fields: name, address, address type, vendor, signal,
//        advertised services, first seen, last seen
// TODO filter: named / unnamed, by signal                                     [SettingsListScreen Choice rows]
// TODO signal history for one device                                          [LineHistoryScreen]
// ACTIVE
// TODO the same pick -> confirm -> run -> result flow as WIFI                 [shared]
// TODO tool list supplied by the product                                      [ListScreen]

// 3. WARDRIVE: collection while moving. A scrolling list of its pages, with
//    START / STOP in the footer.
// TODO LIVE: its own counters: networks logged, BLE devices logged, new this
//        session, 2.4 GHz, 5 GHz, elapsed time                                [DashboardScreen, built in the kit example]
// TODO LIVE: mode picker: Wi-Fi only, BLE only, both                          [SettingsListScreen Choice row]
// TODO NODES: every node at a glance (id, temperature, seconds since heard,
//        state)                                                               [built: nodes example]
// TODO NODES: one node: SCAN, LINK and HEALTH tabs                            [built: nodes example]
// TODO NODES: NETWORK page: identity, pairing, ENROLL, RESET with confirm     [built: nodes example]
// TODO NODES: identify one node (make it blink)                               [Command row]
// TODO SESSIONS: history list (name, date, counts, upload state dot) ->
//        report, upload, export, rename, delete                               [ListScreen + DetailScreen + DialogScreen]
// TODO UPLOADS: WiGLE, WDG Wars, Wardrift: on / off, last result, queue       [SettingsListScreen]
// TODO BRIDGE: phone bridge mode (WarDriveGo, Biscuit, off), link state,
//        queued, sent, dropped, pairing                                       [SettingsListScreen + DetailScreen]
// TODO GPS: fix, satellites, accuracy, speed, heading, time                   [DashboardScreen]
// TODO SETUP: bands, dwell, BLE share, passive / active, auto-start,
//        auto-save, confirm before stopping, keep screen on, re-log
//        threshold, distance units                                            [SettingsListScreen; part built in the settings example]

// 4. ALERTS: detection. Tabs ALERTS, WATCH LIST and HUNT.
// TODO ALERTS: scrolling list (what, evidence level, signal, seen) -> detail  [ListScreen with health marks + DetailScreen]
// TODO   kinds: cameras, body cameras, trackers, skimmers, drone ID           [rows supplied by the product]
// TODO   acknowledge an alert                                                 [built in the events example]
// TODO WATCH LIST: devices to be told about -> add, remove                    [ListScreen; adding needs text entry]
// TODO HUNT: one big signal reading for a chosen device                       [MeterScreen, built]
// TODO DRONE ID detail: id, operator position if broadcast, altitude, speed   [DetailScreen]

// 5. ZIGBEE: the 802.15.4 radio on the board. Tabs SURVEY and DEVICES.
// TODO SURVEY: activity on channels 11 to 26                                  [BarChartScreen]
// TODO DEVICES: scrolling list (address, network id, channel, signal) ->
//        detail                                                               [ListScreen + DetailScreen]

// 6. FILES: everything on the card.
// TODO browse by type: wardrive logs, captures, tracks, client / probe lists  [FileBrowserScreen]
// TODO one file: name, size, date -> delete with confirm                      [DetailScreen + DialogScreen]
// TODO storage used and free                                                  [DashboardScreen card or MeterScreen]
// TODO upload state per file                                                  [ListRow value colour]

// 7. SETTINGS: tabs SCREEN, DEVICE, ALERTS and LOGGING.
// SCREEN
// TODO theme                                                                  [built: settings example]
// TODO brightness                                                             [built: settings example]
// TODO rotation                                                               [built: settings example]
// TODO text size                                                              [built: settings example]
// TODO dim after                                                              [stored only; needs an idle timer]
// TODO touch calibration                                                      [new page]
// DEVICE
// TODO web UI: on / off, address                                              [built as stored values]
// TODO update over the air: check, version found, install with confirm,
//        progress                                                             [SettingsListScreen + DialogScreen + TaskScreen]
// TODO Chameleon bridge: on / off, link state, device, battery, slot          [SettingsListScreen + DetailScreen]
// TODO restore defaults with confirm                                          [built: settings example]
// ALERTS
// TODO minimum evidence level                                                 [built: settings example]
// TODO sound                                                                  [built as a stored value]
// TODO which kinds to alert on                                                [built: settings example]
// LOGGING
// TODO what to record and in which formats                                    [SettingsListScreen]
// TODO auto log                                                               [built as a stored value]

// 8. STATUS: tabs STATUS, DIAGNOSTICS and LOGS.
// TODO STATUS: battery, storage, memory, uptime, version                      [DashboardScreen]
// TODO DIAGNOSTICS: self-check results, counters, last errors                 [DiagnosticsScreen]
// TODO LOGS: scrolling event log, newest first, coloured by level             [ListScreen with health marks]

} // namespace lookout::handheld
