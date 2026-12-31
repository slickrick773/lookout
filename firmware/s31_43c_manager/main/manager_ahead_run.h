// A mapped plate reader, or a police or city camera, just ahead, on the 4.3" board: the handheld's rule (src/reader_ahead.h) asked once a second for the
// place DRIVE's map is drawn from (src/manager_ahead.h), and its bar over the pages, with the
// handheld's notes (src/manager_sound.h). A dimmed screen lights for it as often as the handheld may sound, as the handheld's does. SETTINGS, ALERTS,
// MAPPED ALPR and MAPPED CITY CAMS switch each off. The card's list is read in this loop, inside the gate, as DRIVE's marks are: when the board
// comes into another of the small squares, some 2 km across, or has a new list. Its room is 17 KB of external memory, asked for
// once at the start; without it nothing is told and all else is as it was. The line is counts alone, and never says where.
// Included by manager.cpp after its cameras.
#pragma once
#include "manager_ahead.h"
namespace aheadrun {
using lookout::ReaderAhead;using Readers=lookout::manager::CameraCache<card::CameraReader>;
struct Room {
    static constexpr size_t readersMost=512;               // As on the handheld (map_run.h): no plate reader in the densest list wants for room, and the city cameras have what is left.
    alignas(64) uint8_t block[lookout::manager::cameras::block];   // On a cache line, as the marks' room.
    lookout::manager::MappedCamera mapped[readersMost];ReaderAhead::Told told[ReaderAhead::most];
    card::CameraReader reader;
    Readers readers{reader,mapped,readersMost,block,ReaderAhead::askZoom};
    ReaderAhead rule{told,lookout::manager::aheadFreshMs};
};
static Room* room=nullptr;static bool lights=false;
static void begin() {
    if(void* const at=heap_caps_aligned_alloc(alignof(Room),sizeof(Room),MALLOC_CAP_SPIRAM))room=new(at) Room;
}
// The card's list as it was last read; or another card is in, and nothing is known of it yet.
static void list(const lookout::manager::cameras::Header& header) {if(room)room->readers.card(header);}
static void forget() {if(room)room->readers.forget();}
static void step(lookout::LookoutApp& app,const lookout::manager::Heard& hand,uint32_t now) {
    if(!room)return;
    const auto telling=room->rule.step(now,lookout::manager::aheadFix(hand,now),room->readers,{app.settings().mappedReaders(),app.settings().mappedCityCams()});
    if(!telling)return;
    app.mappedAhead(room->rule.city(),telling==ReaderAhead::Here,room->rule.toneDue());
    lights=lights || room->rule.toneDue();
}
static bool light() {const bool on=lights;lights=false;return on;}
static void line() {
    const auto* c=room?&room->readers:nullptr;
    std::printf("S31AHEAD,room=%d,told=%lu,city=%lu,quiet=%u,whole=%d,narrow=%d,squares=%u,kept=%u,left_out=%lu,city_out=%lu,reads=%lu,failed=%lu\n",c!=nullptr,(unsigned long)(c?room->rule.tellings():0),(unsigned long)(c?room->rule.cities():0),c?static_cast<unsigned>(room->rule.quiet()):0u,
                c && c->whole(),c && room->rule.narrow(),c?static_cast<unsigned>(c->squaresKept()):0u,c?static_cast<unsigned>(c->kept()):0u,(unsigned long)(c?c->leftOut():0),(unsigned long)(c?c->othersLeftOut():0),(unsigned long)(c?c->reads():0),(unsigned long)(c?c->failures():0));
}
}
