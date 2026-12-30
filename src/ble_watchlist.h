#pragma once
#include "recon_data.h"
#include <cstddef>
// The Bluetooth half of the watchlist Lookout ships: what a device advertises, not its address.
//
// Where each line comes from, and how far it has been checked (November 13, 2026):
//
// - "Registered": the number is in the Bluetooth SIG's published assigned numbers under that
//   name. That says who owns the number, not what the product near you is.
// - "Field reports": published by other detector projects and researchers, not registered,
//   and not checked by us against a device.
//
// None of the body camera, glasses or gunshot sensor lines has been seen by Lookout on a real
// device. The body camera lines are registered to the maker, so they warn: told, less loudly
// than an alert. The glasses lines only mark the row (corroborating), and so do the gunshot sensor
// lines (see below). The one body camera name warns.
//
// Limit: the scan reads up to eight 16-bit services from a device in a pass; a ninth or later
// one is not tried.
#ifndef LOOKOUT_TRACKER_MINUTES
#define LOOKOUT_TRACKER_MINUTES 10
#endif
namespace lookout {
inline constexpr recon::BleWatchEntry bleWatchShippedEntries[]={
    // By name. Flipper is HIGH by the owner's 2026-11-17 ruling.
    {recon::noCompany,"Flipper","FLIPPER",recon::watchAlert},
    {recon::noCompany,"Meshtastic","MESHTASTIC",recon::watchCorroborate},
    {recon::noCompany,"WardriveESP","WARDRIVE RIG",recon::watchCorroborate},
    // Serial services used by Flipper Zero variants; stronger identity than a changeable name.
    // Compared with SquachWatch's source; not yet board-verified by Lookout. 0x3080 is the same for
    // one that does not say its colour. The maker number is registered to Flipper Devices.
    {0x0E29,"","FLIPPER",recon::watchAlert},
    {recon::noCompany,"","FLIPPER",recon::watchAlert,0x3080},
    {recon::noCompany,"","FLIPPER",recon::watchAlert,0x3081},
    {recon::noCompany,"","FLIPPER",recon::watchAlert,0x3082},
    {recon::noCompany,"","FLIPPER",recon::watchAlert,0x3083},
    // Advertised names are self-reported. Flock names raise HIGH by owner ruling.
    {recon::noCompany,"BodyWorn","BODY CAM",recon::watchWarn},
    {recon::noCompany,"Flock","FLOCK NAME",recon::watchAlert},
    // The battery pack of a Flock plate reader: its name is Penguin and a serial number, or "FS Ext
    // Battery", and its maker's number is Xuntong's. Facts from the notes of flock-you
    // (colonelpanichacks, MIT), which has them from a Flock camera's own firmware, and from
    // ryanohoro.com; no code was taken. Any name that
    // begins so, by the owner's ruling of 2026-12-17, to be narrowed if it cries wolf: all 17,410 in
    // flock-you's public rows go on with a hyphen and a number, but the one a phone app called a Flock
    // camera on 2026-12-15, near a known camera, was "Penguin" alone, and the drive's own
    // record has it with Bose's maker number (0x009E). What it was is not known. The number alone is HIGH too, by
    // the owner's ruling of 2026-12-17: what else Xuntong makes is not known. In the one published
    // packet that number came in the scan response, which PASSIVE SCAN does not ask for.
    // Since March 2025 the packs are said to send the serial alone for a name. Counted by us in
    // flock-you's public rows: of 17,399 serials 17,398 begin with the last digit of a year, a month
    // and a day (2022 and 2023). So ten digits of that shape are a medium alert, with nothing asked.
    // About 3 in 100 made-up ten-digit names would fit too. That later packs keep to the shape is our
    // inference: none has been heard.
    // 2026-12-18: a name that only
    // begins Penguin is broad, and the number says who made the radio module, not what it is in, so each is
    // a medium alert and no longer a high one; the dated serial fits unrelated things and only marks the row.
    // "FS Ext Battery" is the pack's own name and stays high.
    {recon::noCompany,"Penguin","FLOCK BATTERY",recon::watchWarn},
    {recon::noCompany,"FS Ext Batte","FLOCK BATTERY",recon::watchAlert},
    {0x09C8,"","FLOCK BATTERY",recon::watchWarn},
    {recon::noCompany,"","FLOCK BATTERY",recon::watchCorroborate,0,0xFFFF,0,recon::nameDatedSerial},
    // A name other projects list for a Flock unit, unproven. Marked only until 2026-12-18; a medium
    // alert since, by the owner's word that day.
    {recon::noCompany,"Pigvision","FLOCK NAME",recon::watchWarn},
    // Trackers: marked, and an alert once listed LOOKOUT_TRACKER_MINUTES and still heard.
    // Apple's message of a thing away from its owner says what kind it is (AirGuard, seemoo-lab):
    // tags and AirPods are told if they stay; an Apple phone, tablet or laptop is only marked. The
    // last line is for a node from before 2026-12-17, which does not pass the kind on.
    {0x004C,"","AIRTAG",recon::watchCorroborate,0,recon::bleFindMy(recon::FindMy::AirTag),LOOKOUT_TRACKER_MINUTES},
    {0x004C,"","FIND MY TAG",recon::watchCorroborate,0,recon::bleFindMy(recon::FindMy::Accessory),LOOKOUT_TRACKER_MINUTES},
    {0x004C,"","AIRPODS",recon::watchCorroborate,0,recon::bleFindMy(recon::FindMy::AirPods),LOOKOUT_TRACKER_MINUTES},
    {0x004C,"","APPLE DEVICE",recon::watchCorroborate,0,recon::bleFindMy(recon::FindMy::AppleDevice)},
    {0x004C,"","FIND MY TAG",recon::watchCorroborate,0,0x1219,LOOKOUT_TRACKER_MINUTES},
    {recon::noCompany,"","TILE",recon::watchCorroborate,0xFEED,0xFFFF,LOOKOUT_TRACKER_MINUTES},
    {recon::noCompany,"","TILE",recon::watchCorroborate,0xFEEC,0xFFFF,LOOKOUT_TRACKER_MINUTES},
    {recon::noCompany,"","TILE",recon::watchCorroborate,0xFD84,0xFFFF,LOOKOUT_TRACKER_MINUTES},
    {recon::noCompany,"","SMARTTAG",recon::watchCorroborate,0xFD5A,0xFFFF,LOOKOUT_TRACKER_MINUTES},
    {recon::noCompany,"","SMARTTAG",recon::watchCorroborate,0xFD59,0xFFFF,LOOKOUT_TRACKER_MINUTES},
    {recon::noCompany,"","TRACKER",recon::watchCorroborate,0xFCB2,0xFFFF,LOOKOUT_TRACKER_MINUTES},
    // Chipolo: SIG-assigned services and company ID, same staying policy as other trackers.
    {recon::noCompany,"","TRACKER",recon::watchCorroborate,0xFE33,0xFFFF,LOOKOUT_TRACKER_MINUTES},
    {recon::noCompany,"","TRACKER",recon::watchCorroborate,0xFE65,0xFFFF,LOOKOUT_TRACKER_MINUTES},
    {0x08C3,"","TRACKER",recon::watchCorroborate,0,0xFFFF,LOOKOUT_TRACKER_MINUTES},
    // Google's Find Hub network, by its accessory specification (read 2026-12-13): a tracker sends
    // data for service 0xFEAA beginning 0x40, or 0x41 once it is in the mode against unwanted
    // tracking, and no maker number. Eddystone beacons send data for the same service, beginning
    // 0x00, 0x10, 0x20 or 0x30: the service alone is on no line. Something that sends a maker
    // number, or data for another service first, is not tried by these lines. Its address changes
    // about every 1024 seconds in the first mode and once a day in the second, and the minutes
    // are counted from when an address was first listed: in the first mode one that stays is told
    // ten to twenty minutes on, and again ten minutes into each later address.
    // None seen by Lookout on a real device.
    {recon::noCompany,"","FIND HUB TAG",recon::watchCorroborate,0xFEAA,recon::bleDataBegins(0x40),LOOKOUT_TRACKER_MINUTES},
    {recon::noCompany,"","FIND HUB TAG",recon::watchCorroborate,0xFEAA,recon::bleDataBegins(0x41),LOOKOUT_TRACKER_MINUTES},
    // Drones: the ASTM Remote ID service, registered as such. An alert at once.
    {recon::noCompany,"","DRONE ID",recon::watchAlert,0xFFFA},
    // Body cameras. Services registered to Axon Enterprise (0xFC81) and to TASER International,
    // its earlier name (0xFE6B, 0xFE6C); maker number registered to TASER International. The
    // maker makes other equipment too, so this says its radio is near, not that a camera is on.
    // Called AXON GEAR since 2026-12-18: the numbers say whose it is, and BODY CAM said more.
    {recon::noCompany,"","AXON GEAR",recon::watchAlert,0xFC81},
    {recon::noCompany,"","AXON GEAR",recon::watchAlert,0xFE6B},
    {recon::noCompany,"","AXON GEAR",recon::watchAlert,0xFE6C},
    {0x034D,"","AXON GEAR",recon::watchAlert},
    // By the name one camera gave: seen once, November 13, 2026, by another tool on a drive, on a
    // device with the maker's registered address. An alert, as that address is.
    {recon::noCompany,"Axon Device","AXON GEAR",recon::watchAlert},
    // Glasses with cameras. 0xFD5F is registered to Meta Platforms Technologies; that it is what
    // the camera glasses send is from field reports. Meta's general maker number is left out:
    // its headsets send it too. A medium alert, by the owner's choice, since December 3, 2026,
    // when a pair heard on a drive marked the row and told no one. The other three are makers
    // of glasses, registered: Luxottica, Snapchat, Vuzix; and Snapchat's service. Medium alerts
    // too, by the owner's choice the same day.
    // Since 2026-12-17, by the owner's ruling: Luxottica's number and Meta's service together are
    // HIGH, as both make the camera glasses; either alone only marks the row, since phones with
    // Meta's apps are said to send the service too; the two brands by name are MED.
    {0x0D53,"","CAM GLASSES",recon::watchAlert,0xFD5F},
    {recon::noCompany,"Ray-Ban","CAM GLASSES",recon::watchWarn},
    {recon::noCompany,"Oakley","CAM GLASSES",recon::watchWarn},
    {recon::noCompany,"","CAM GLASSES",recon::watchCorroborate,0xFD5F},
    {0x0D53,"","SMART GLASSES",recon::watchCorroborate},
    // Even Realities, registered: glasses with a screen. Whether any has a camera was not checked.
    {0x10F9,"","SMART GLASSES",recon::watchCorroborate},
    {0x03C2,"","SMART GLASSES",recon::watchWarn},
    {0x060C,"","SMART GLASSES",recon::watchWarn},
    {recon::noCompany,"","SMART GLASSES",recon::watchWarn,0xFE45},
    // Action cameras, alerts by the owner's ruling of December 5, 2026. GoPro: its maker number
    // and its two services, all registered to GoPro, Inc. Insta360: 0x10D7 is registered to its
    // maker, Arashi Vision; 0x1A2B is not registered to anyone and is a field report: one camera
    // sent it on a drive that day, heard by another tool, from an address in the maker's
    // registered block. Something else may send 0x1A2B. None seen by Lookout on a real device.
    {0x02F2,"","ACTION CAM",recon::watchAlert},
    {recon::noCompany,"","ACTION CAM",recon::watchAlert,0xFEA6},
    {recon::noCompany,"","ACTION CAM",recon::watchAlert,0xFEA5},
    {0x10D7,"","ACTION CAM",recon::watchAlert},
    // Insta360's four services, registered to the same maker.
    {recon::noCompany,"","ACTION CAM",recon::watchAlert,0xFC2D},
    {recon::noCompany,"","ACTION CAM",recon::watchAlert,0xFC2E},
    {recon::noCompany,"","ACTION CAM",recon::watchAlert,0xFC2F},
    {recon::noCompany,"","ACTION CAM",recon::watchAlert,0xFC30},
    // 0x1A2B, registered to no one and from one report, only marks the row since 2026-12-18.
    {0x1A2B,"","ACTION CAM",recon::watchCorroborate},
    // Adult toys, alerts by the owner's ruling of December 7, 2026. Names are those the open
    // buttplug.io device files give (version 5.57, read that day): what each maker's toys call
    // themselves, self-reported. Lovense: names beginning LVS- or LOVE-, and maker number
    // 0x026C with FF 21 after it, which is registered to someone else and used unregistered.
    // Satisfyer: a name beginning "SF " from a radio with Realtek's maker number, both at once.
    // Kiiroo, WOWTech Canada (We-Vibe, Womanizer) and FUN FACTORY: maker numbers registered to
    // them; whether their toys send the number is not known. We-Vibe, Lelo, Svakom and Magic
    // Motion name their toys in ordinary words (Sync, Nova, Switch, Curve), left out: they
    // would cry wolf. None seen by Lookout on a real device.
    // Kiiroo by name too, by the owner's ruling of December 10, 2026: KEON, Onyx2 and Launch,
    // from the same device files (5.57, read again that day). A name is compared from its
    // start with capitals as sent, so KEON WIFI, KEON2 and Onyx2.1 match too; Keon R2, Onyx+
    // and ONYX do not. Launch is an ordinary word: anything whose name begins with it is told.
    {recon::noCompany,"LVS-","ADULT TOY",recon::watchAlert},
    {recon::noCompany,"LOVE-","ADULT TOY",recon::watchAlert},
    {0x026C,"","ADULT TOY",recon::watchAlert,0,0xFF21},
    {0x005D,"SF ","ADULT TOY",recon::watchAlert},
    {0x05A5,"","ADULT TOY",recon::watchAlert},
    {0x0285,"","ADULT TOY",recon::watchAlert},
    {0x0B51,"","ADULT TOY",recon::watchAlert},
    {recon::noCompany,"OhMiBod","ADULT TOY",recon::watchAlert},
    {recon::noCompany,"The Handy","ADULT TOY",recon::watchAlert},
    {recon::noCompany,"OHD_hw","ADULT TOY",recon::watchAlert},
    {recon::noCompany,"HISMITH","ADULT TOY",recon::watchAlert},
    {recon::noCompany,"KEON","ADULT TOY",recon::watchAlert},
    // Launch was on this list until 2026-12-18: an ordinary word, and it cried wolf by design.
    {recon::noCompany,"Onyx2","ADULT TOY",recon::watchAlert},
    // BLE serial modules, marked only, by the owner's word of 2026-12-12: hobby parts as often as
    // anything else, and no published case of a skimmer on one (the Bluetana study, USENIX
    // Security 2019, says police contacts had met no BLE pump skimmer; those it found were Classic
    // modules, which this radio cannot hear). The HM-10's datasheet (DSD TECH, its section
    // "System advert packet") gives maker data beginning "HM", 0x48 0x4D, then the module's
    // address: maker number 0x4D48, which the Bluetooth SIG has not assigned (its list ends at
    // 0x115D, read that day). Its default name is HMSoft, from the same datasheet. Its 0xFFE0
    // service is in the GATT table after a connection; whether it is advertised is not known, and
    // cheap tags and lights use 0xFFE0 too, so it is left out. Named after ESP32-DIV's skimmer
    // list (cifertech, MIT licence, commit 90f7967); its other names are left out: Classic, or
    // defaults not checked. None seen by Lookout on a real device.
    {0x4D48,"","BLE SERIAL",recon::watchCorroborate},
    {recon::noCompany,"HMSoft","BLE SERIAL",recon::watchCorroborate},
    // Added 2026-12-17 as marked only, each registered to its maker with the Bluetooth SIG; that the
    // thing sends it is not shown for any. Motorola Solutions makes radios for the police and for
    // shops, hotels and schools. DJI's number is on its controllers and cameras too. Verkada and Axis
    // make fixed cameras, PLAUD a small voice recorder.
    // Tried from the test handheld, 2026-12-18, and raised to a medium alert that day by the owner's ruling: the radio, drone and recorder
    // lines here, the gunshot sensor lines below, and the BodyWorn and Pigvision names above. The fixed
    // cameras stay marked only.
    {0x04EC,"","RADIO",recon::watchWarn},
    {recon::noCompany,"","RADIO",recon::watchWarn,0xFD8E},
    {recon::noCompany,"","RADIO",recon::watchWarn,0xFE04},
    {0x08AA,"","DJI GEAR",recon::watchWarn},             // DRONE until 2026-12-18: the number is on its cameras and controllers too.
    {recon::noCompany,"","CAMERA",recon::watchCorroborate,0xFD3A},
    {recon::noCompany,"","CAMERA",recon::watchCorroborate,0xFD3B},
    {recon::noCompany,"","CAMERA",recon::watchCorroborate,0xFC2C},
    {0x0D5B,"","CAMERA",recon::watchCorroborate},
    {0x0FB2,"","RECORDER",recon::watchWarn},
    // Motive's truck cameras and gateways, HIGH as its address block is, and
    // told a pack at a time (truck_group.h). Its maker number and its two services, all registered to Motive
    // Technologies. Which of its products send them is not known, and none has been met by Lookout.
    {0x036E,"","MOTIVE",recon::watchAlert},
    {recon::noCompany,"","MOTIVE",recon::watchAlert,0xFC70},
    {recon::noCompany,"","MOTIVE",recon::watchAlert,0xFC6D},
    // Gunshot sensors: five services from field reports. Not registered numbers, so something
    // else may use them.
    // Marked only again since 2026-12-18, after one day as medium alerts.
    {recon::noCompany,"","GUNSHOT SENSOR",recon::watchCorroborate,0x3100},
    {recon::noCompany,"","GUNSHOT SENSOR",recon::watchCorroborate,0x3200},
    {recon::noCompany,"","GUNSHOT SENSOR",recon::watchCorroborate,0x3300},
    {recon::noCompany,"","GUNSHOT SENSOR",recon::watchCorroborate,0x3400},
    {recon::noCompany,"","GUNSHOT SENSOR",recon::watchCorroborate,0x3500},
};
inline constexpr std::size_t bleWatchShipped=sizeof bleWatchShippedEntries/sizeof bleWatchShippedEntries[0];
}
