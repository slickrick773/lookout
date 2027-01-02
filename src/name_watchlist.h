#pragma once
#include "flock_probe.h"
#include "recon_data.h"
#include <cstddef>
// The network names Lookout watches for: what a network calls itself, capitals or not, tried
// when its address names nothing on the list.
//
// Where each comes from: they are the names another detector on this board
// watches for, taken as facts and not as code. None has been seen by Lookout on a real device.
// Each is a high alert all the same: a thing that calls
// itself one of these is to be told as loudly as anything. A short start such as "AB2-" could
// be somebody's home network: that is the cost of matching by name.
//
// One the other detector has was left out, by the owner's choice: a deauther's default name,
// which is also a common joke name for a network.
namespace lookout {
inline constexpr recon::NameWatchEntry nameWatchShippedEntries[]={
    // Body cameras, by model, and the maker's field equipment.
    {"AB2-","BODY CAM",recon::watchAlert},
    {"AB3-","BODY CAM",recon::watchAlert},
    {"AB4-","BODY CAM",recon::watchAlert},
    {"AXON-","BODY CAM",recon::watchAlert},
    // A plate reader while it is being set up. Any name that starts with the word, hyphen or
    // not: the owner's choice, since few other things are called so and a camera missed costs
    // more than a network wrongly marked.
    {"Flock","FLOCK NAME",recon::watchAlert},
    // Not a network's name but how a device asks for one, put in the name's place by flockProbe()
    // (src/flock_probe.h): the way Flock's cameras do, and from such an address only.
    {"LIKE FLOCK","FLOCK WI-FI",recon::watchWarn},
    {"MAYBE FLOCK","FLOCK WI-FI",recon::watchCorroborate},
    // A tool for attacking Wi-Fi networks, by the name it has when its owner has not changed it.
    {"Pineapple_","PINEAPPLE",recon::watchAlert},
    // The three air events (PWNAGOTCHI, DEAUTH FLOOD, EVIL TWIN) are NOT names: src/air_alerts.h hands them to
    // the alert list itself, with their own levels, so a real network merely named one of them does not alert.
    // Dash cameras and action cameras, by how the camera names its own network when its owner has
    // not renamed it. Most dash cameras use a general Wi-Fi chip, so their
    // address names no camera maker and the name is all there is. These are the makers' default
    // names as commonly reported, plus two general ones cheap dash cameras ship with; not from
    // a registry, and none checked by us against a camera. Alerts all the
    // same. A renamed camera is not caught, and a network somebody named so is.
    {"BlackVue","DASH CAM",recon::watchAlert},
    {"VIOFO","DASH CAM",recon::watchAlert},
    {"70mai","DASH CAM",recon::watchAlert},
    {"Nextbase","DASH CAM",recon::watchAlert},
    {"Thinkware","DASH CAM",recon::watchAlert},
    {"DDPAI","DASH CAM",recon::watchAlert},
    {"Vantrue","DASH CAM",recon::watchAlert},
    {"Rexing","DASH CAM",recon::watchAlert},
    {"ROVE_","DASH CAM",recon::watchAlert},
    {"CarDV","DASH CAM",recon::watchAlert},
    {"DashCam","DASH CAM",recon::watchAlert},
    // A fleet's dash camera, by its maker's own help pages: its hotspot is named so, with the last four digits of
    // the camera's number. The whole shape, since other dash cameras are named Dash-Cam and more. Common on a road
    // and short enough for anyone to choose, so it marks the row only.
    {"Dash-","DASH CAM",recon::watchCorroborate,0,recon::nameFourDigits},
    {"GoPro","ACTION CAM",recon::watchAlert},
    // Small cameras made to be hidden, sold under many names and used with the LookCam app: until one is set up, its
    // network's name is its number, which begins so. Published by a researcher who took one apart.
    {"GHBB-","SPY CAMERA",recon::watchWarn},
    {"FHBB-","SPY CAMERA",recon::watchWarn},
    {"BHCC-","SPY CAMERA",recon::watchWarn},
    // Drones: not a name but what the network broadcasts, Remote ID. An alert at once.
    {"","DRONE ID",recon::watchAlert,recon::networkRemoteId},
};
inline constexpr std::size_t nameWatchShipped=sizeof nameWatchShippedEntries/sizeof nameWatchShippedEntries[0];
}
