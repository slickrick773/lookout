// A match's row for the card (src/manager_matches.h). Made-up names, locally administered addresses, a
// made-up place within a degree of nothing.
#include "manager_matches.h"
#include <cassert>
#include <cstdio>
#include <cstring>
namespace matches=lookout::manager::matches;
int main() {
    char text[matches::rowRoom];
    matches::Row r;r.ms=123456;r.radio="WIFI";r.label="MADE UP CAMERA";r.alert=true;r.name="Cam,\"one\" longer than twelve";r.detail="6";r.dbm=-61;
    const uint8_t address[6]={0x02,0x00,0x00,0x10,0x20,0x30};std::memcpy(r.address,address,6);
    // No place: the two columns are there and empty.
    std::size_t n=matches::line(text,sizeof text,r);
    assert(n && n==std::strlen(text) && !std::strcmp(text,"123456,WIFI,MADE UP CAMERA,ALERT,02:00:00:10:20:30,Cam__one_ lo,6,-61,,\n"));
    // A place, a warn, a Bluetooth row with a maker number.
    r.placed=true;r.latitude=0.123456;r.longitude=-0.654321;r.warn=true;r.radio="BLE";r.name="";r.detail="0x004C";
    n=matches::line(text,sizeof text,r);
    assert(n && !std::strcmp(text,"123456,BLE,MADE UP CAMERA,WARN,02:00:00:10:20:30,,0x004C,-61,0.123456,-0.654321\n"));
    // Marked only.
    r.alert=false;r.placed=false;
    n=matches::line(text,sizeof text,r);
    assert(n && std::strstr(text,",CORROBORATE,"));
    // As many columns as the header names, every time.
    const auto commas=[](const char* s){unsigned c=0;for(;*s;++s)c+=*s==',';return c;};
    assert(commas(text)==commas(matches::header));
    // No room: nothing, and not a cut row.
    assert(matches::line(text,40,r)==0);
    std::puts("manager matches: pass");
    return 0;
}
