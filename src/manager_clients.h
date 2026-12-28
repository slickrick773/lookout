#pragma once
// A manager's clients and probes file: the handheld's own rows (src/client_record.h), of the Wi-Fi devices
// nodes hand over. The handheld writes them from its scan's task after each pass, whether or not anything
// is recording; here a pass is the feed's (src/manager_feed.h), and the card belongs to another task, so
// the work is in two halves with a queue between them:
//   ClientRows, in the pass's task: of a list a pass has just left, each row that pass heard and that has
//     not gone under its device and name, offered once. One there was no room for is not marked, and is
//     offered again at the next pass that hears it, as on the handheld.
//   ClientFile, in the card's task: each row's text, gathered in one piece of memory and written together.
//     A row counts as written only when the card took the piece it was in.
// The place is a handheld's last word of where it is (manager_record.h, stamp), when there is one; a row
// without is written with its two columns empty, as the handheld writes one without a fix.
// Pure: no card, no clock, no queue. Each half has one caller. Counts only.
#include "client_record.h"
#include "skateboard/core/wigle.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout::manager {
// What the pass's task hands the card's: a row as the pass left it, and the board's uptime at that pass.
struct ClientLine {uint32_t atMs=0;uint8_t probe=0;skateboard::core::DeviceRow row{};};
class ClientRows {
public:
    struct Counts {uint32_t clients=0,probes=0,noRoom=0;};       // Rows handed on, of each kind; rows there was no room for.
    // One list after a pass. `offer(line)` says whether the row was taken.
    template<class Offer> void pass(bool probes,const skateboard::core::DeviceRow* rows,std::size_t count,uint32_t nowMs,Offer offer) {
        ClientMarks& marks=probes?probes_:clients_;
        for(std::size_t i=0;i<count;++i) {
            const auto& row=rows[i];
            if(row.lastSeconds || !marks.due(i,row))continue;    // Only what this pass heard.
            ClientLine line;line.atMs=nowMs;line.probe=probes;line.row=row;
            if(!offer(line)){++counts_.noRoom;continue;}
            marks.wrote(i,row);++(probes?counts_.probes:counts_.clients);
        }
    }
    const Counts& counts() const {return counts_;}
private:
    ClientMarks clients_,probes_;Counts counts_;
};
// A row's text for the card, with its line end: 0 when it does not fit. No place: the two columns empty.
inline std::size_t clientText(char* out,std::size_t room,const ClientLine& line,const skateboard::core::wigle::Stamp* at) {
    char where[32];
    if(at)std::snprintf(where,sizeof where,"%.6f,%.6f",at->latitude,at->longitude);else std::snprintf(where,sizeof where,",");
    return ClientRecord::format(out,room,line.atMs,line.probe!=0,line.row,where);
}
class ClientFile {
public:
    static constexpr std::size_t lineRoom=160;                   // The handheld's own room for a line.
    // Rows the card took, of each kind, and how many of them had a place; rows it did not take, or that
    // came with no file to go to; bytes the card took.
    struct Counts {uint32_t clients=0,probes=0,placed=0,refused=0,bytes=0;};
    ClientFile(char* room,std::size_t size) : room_(room),size_(room?size:0) {}
    // One row into the piece. `write(text,length)` is asked only when the piece is full, and says whether
    // the card took it. False when the row was lost: it did not fit, or the piece before it was not taken.
    template<class Write> bool add(const ClientLine& line,const skateboard::core::wigle::Stamp* at,Write write) {
        char text[lineRoom];
        const std::size_t length=clientText(text,sizeof text,line,at);
        if(!length || length>size_){++counts_.refused;return false;}
        if(used_+length>size_)flush(write);                      // Whether or not it was taken, the piece is empty again.
        std::memcpy(room_+used_,text,length);used_+=length;
        ++(line.probe?probes_:clients_);if(at)++placed_;
        return true;
    }
    // What waits, to the card. True when nothing waited or the card took it; what it did not take is lost,
    // and counted so.
    template<class Write> bool flush(Write write) {
        if(!used_)return true;
        const bool ok=write(static_cast<const char*>(room_),used_);
        if(ok){counts_.clients+=clients_;counts_.probes+=probes_;counts_.placed+=placed_;counts_.bytes+=static_cast<uint32_t>(used_);}
        else counts_.refused+=clients_+probes_;
        used_=0;clients_=probes_=placed_=0;
        return ok;
    }
    // A row that came with no file to go to.
    void turnedAway() {++counts_.refused;}
    bool waiting() const {return used_!=0;}
    const Counts& counts() const {return counts_;}
private:
    char* room_;std::size_t size_,used_=0;uint32_t clients_=0,probes_=0,placed_=0;Counts counts_;
};
}
