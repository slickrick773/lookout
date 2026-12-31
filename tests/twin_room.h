#pragma once
// What the air tells, with the memory the evil twin is found with given to it as a board gives it. For the desk tests.
#include "air_alerts.h"
#include <memory>
struct WatchedAir : lookout::airalert::Findings {
    explicit WatchedAir(LocationSource where=nullptr):Findings(where) {twinRoom(room.get());}
    std::unique_ptr<lookout::airalert::TwinWatch::Room> room=std::make_unique<lookout::airalert::TwinWatch::Room>();
};
