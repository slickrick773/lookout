// The per-node line: as many fields as the header names, in its order, and it fits its buffer
// at the largest figures.
#include "node_record.h"
#include <cassert>
#include <cstdio>
#include <string>
static int fields(const std::string& line) {int n=1;for(char c:line)n+=c==',';return n;}
int main() {
    using lookout::NodeRecord;
    char line[256];
    NodeRecord r;
    r.atMs=971323;r.pass=740;r.id[0]=0x02;r.id[1]=0xAB;r.id[2]=0x0C;r.liveNodes=11;r.ageMs=1379;r.signal=-46;r.build=5;
    r.askedChannels=3;r.appliedChannels=3;r.dwellMs=110;r.active=true;r.asAsked=true;r.upSeconds=763;r.sweeps=448;r.sent=2310;r.gaveUp=26;
    r.detailed=true;r.queue=14;r.queueMost=160;r.dropped=0;r.delivered=5000;r.retries=31;
    r.frames=640;r.rows=5804;r.rowsNew=5100;r.rowsRepeat=700;r.rowsNoRoom=4;r.restartsSeen=1;r.reset=1;r.starts=1;
    const std::size_t n=r.format(line,sizeof line);
    assert(n && std::string(line)=="971323,740,02AB0C,11,1379,-46,5,3,3,110,1,1,763,448,2310,26,1,14,160,0,5000,31,640,5804,5100,700,4,1,1,1,\n");
    r.scanCounted=true;r.scanOver=17;                                   // A node that says: the figure; one that does not: empty.
    assert(r.format(line,sizeof line) && std::string(line).rfind(",1,1,1,17\n")==std::string(line).size()-10);
    const std::string header=NodeRecord::header;
    assert(fields(header)==31 && fields(line)==31 && header.back()=='\n');
    assert(header.rfind("uptime_ms,pass,node,live_nodes,",0)==0 && header.find(",rows_new_total,rows_repeat_total,rows_no_room_total,restarts_seen,reset,starts,scan_over_total\n")!=std::string::npos);
    // The largest figures still fit; too little room gives nothing, not half a line.
    NodeRecord big;big.atMs=big.pass=big.ageMs=big.upSeconds=big.sweeps=big.sent=big.gaveUp=big.dropped=big.delivered=big.retries=0xFFFFFFFFu;
    big.frames=big.rows=big.rowsNew=big.rowsRepeat=big.rowsNoRoom=0xFFFFFFFFu;big.id[0]=big.id[1]=big.id[2]=0xFF;big.liveNodes=32;big.signal=-128;
    big.build=65535;big.askedChannels=big.appliedChannels=64;big.dwellMs=2000;big.queue=big.queueMost=65535;big.restartsSeen=65535;big.reset=255;big.starts=65535;big.active=big.asAsked=big.detailed=big.scanCounted=true;big.scanOver=0xFFFFFFFFu;
    assert(big.format(line,sizeof line) && fields(line)==31);
    assert(big.format(line,64)==0);
    std::printf("node record: 31 fields under their header; the largest line fits\n");
}
