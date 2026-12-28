// A manager's clients and probes file (src/manager_clients.h), on the desk: a row is handed on once, at the
// pass that hears it, and again when its network or the name it asked for changes; one there was no room
// for is tried again; the text is the handheld's own, with the place a handheld last said or none; a row
// counts as written only when the card took it. Made-up devices and networks, locally administered
// addresses, a made-up place within a degree of nothing.
#include "manager_clients.h"
#include "manager_record.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
namespace link=skateboard::core::nodelink;
using lookout::manager::ClientFile;using lookout::manager::ClientLine;using lookout::manager::ClientRows;
using skateboard::core::DeviceRow;
namespace {
DeviceRow client(uint32_t id,uint8_t last,uint8_t network,uint16_t heardAgo=0) {
    DeviceRow r{};r.id=id;const uint8_t a[6]={0x02,0,0,0,0,last},ap[6]={0x02,0,0x5E,0,0,network};
    std::memcpy(r.address,a,6);skateboard::core::clientNetworkName(r.name,ap);r.signal=-61;r.service=36;r.timesSeen=3;r.lastSeconds=heardAgo;
    return r;
}
DeviceRow probe(uint32_t id,uint8_t last,const char* asked) {
    DeviceRow r{};r.id=id;const uint8_t a[6]={0x06,0,0,0,0,last};
    std::memcpy(r.address,a,6);std::snprintf(r.name,sizeof r.name,"%s",asked);r.random=1;r.signal=-70;r.timesSeen=1;
    return r;
}
int fields(const std::string& line) {                    // Commas outside quotes.
    int n=1;bool quoted=false;
    for(char c:line){if(c=='"')quoted=!quoted;else if(c==',' && !quoted)++n;}
    return n;
}
}
int main() {
    {   // The pass's half.
        static ClientRows rows;std::vector<ClientLine> got;bool room=true;
        const auto offer=[&](const ClientLine& l){if(room)got.push_back(l);return room;};
        DeviceRow list[3]={client(7,0x51,1),client(8,0x52,1,4),client(9,0x53,2)};
        rows.pass(false,list,3,2000,offer);
        // The one not heard this pass waits; the two heard go, with the pass's uptime and as they stood.
        assert(got.size()==2 && got[0].row.id==7 && got[1].row.id==9 && got[0].atMs==2000 && !got[0].probe && got[0].row.service==36);
        rows.pass(false,list,3,4000,offer);assert(got.size()==2);           // Heard again as they were: nothing.
        list[0].signal=-40;list[0].timesSeen=9;rows.pass(false,list,3,6000,offer);assert(got.size()==2);
        list[1].lastSeconds=0;rows.pass(false,list,3,8000,offer);            // The third is heard at last.
        assert(got.size()==3 && got[2].row.id==8 && got[2].atMs==8000);
        const uint8_t other[6]={0x02,0,0x5E,0,0,9};skateboard::core::clientNetworkName(list[0].name,other);
        rows.pass(false,list,3,10000,offer);assert(got.size()==4 && got[3].row.id==7);   // On another network: again.
        list[2]=client(10,0x54,2);rows.pass(false,list,3,12000,offer);assert(got.size()==5 && got[4].row.id==10);   // The place in the list changed hands.
        // No room: counted, not marked, and offered again at the next pass that hears it.
        list[1]=client(11,0x55,3);room=false;rows.pass(false,list,3,14000,offer);
        assert(got.size()==5 && rows.counts().noRoom==1);
        list[1].lastSeconds=2;room=true;rows.pass(false,list,3,16000,offer);assert(got.size()==5);   // Not heard this pass: it waits.
        list[1].lastSeconds=0;rows.pass(false,list,3,18000,offer);assert(got.size()==6 && got[5].row.id==11);
        // The probes' list is marked apart: the same place in it, under the same number, is still due.
        DeviceRow asking[2]={probe(7,0x61,"MADE UP NET"),probe(12,0x62,"")};
        rows.pass(true,asking,2,20000,offer);
        assert(got.size()==8 && got[6].probe && got[7].probe && got[6].row.id==7);
        std::snprintf(asking[0].name,sizeof asking[0].name,"ANOTHER NET");rows.pass(true,asking,2,22000,offer);
        assert(got.size()==9 && got[8].row.id==7);                                              // Asking for another name: again.
        assert(rows.counts().clients==6 && rows.counts().probes==3 && rows.counts().noRoom==1);
        rows.pass(false,nullptr,0,24000,offer);assert(got.size()==9);                           // An empty list: nothing.
    }
    {   // The text: the handheld's own, with a place or with none.
        char text[ClientFile::lineRoom],theirs[ClientFile::lineRoom];
        ClientLine l;l.atMs=90500;l.row=client(7,0x51,1);l.row.random=1;
        skateboard::core::wigle::Stamp at;at.latitude=0.5;at.longitude=-0.25;
        std::size_t n=lookout::manager::clientText(text,sizeof text,l,&at);
        assert(n && std::string(text)=="90500,client,02:00:00:00:00:51,1,02:00:5E:00:00:01,,-61,36,3,0.500000,-0.250000\n");
        assert(lookout::ClientRecord::format(theirs,sizeof theirs,90500,false,l.row,"0.500000,-0.250000")==n && !std::strcmp(text,theirs));
        n=lookout::manager::clientText(text,sizeof text,l,nullptr);
        assert(n && std::string(text)=="90500,client,02:00:00:00:00:51,1,02:00:5E:00:00:01,,-61,36,3,,\n");
        l.probe=1;l.row=probe(9,0x61,"A,\"B\" net");
        n=lookout::manager::clientText(text,sizeof text,l,nullptr);
        assert(n && std::string(text)=="90500,probe,06:00:00:00:00:61,1,,\"A,\"\"B\"\" net\",-70,,1,,\n");
        assert(fields(text)==fields(lookout::ClientRecord::header) && fields(text)==11);
        // A row of the longest address, name and numbers fits a line's room (the longest place is the handheld's own test's).
        DeviceRow big{};big.id=1;std::memset(big.address,0xFF,6);std::memset(big.name,'"',12);big.signal=-128;big.timesSeen=0xFFFF;big.random=1;
        l.atMs=0xFFFFFFFFu;l.row=big;
        n=lookout::manager::clientText(text,sizeof text,l,&at);
        assert(n && n+6<sizeof text && fields(text)==11);                                      // Six to spare for a place at its longest.
        assert(lookout::manager::clientText(text,40,l,&at)==0);                                // No room: nothing, not half a row.
    }
    {   // The place is the one a handheld said, for as long as the record holds it good.
        static skateboard::core::RecordGate::Entry gate[8];
        lookout::manager::Record record(gate,8);
        const uint8_t hand[3]={0xC0,0x00,0x05};
        link::PositionNow p;p.marks=link::HasFix|link::HasTime;p.latitudeE7=5000000;p.longitudeE7=-2500000;p.hdopTenths=12;p.utc=1700000000;
        skateboard::core::wigle::Stamp at;
        assert(!record.stamp(500,at));                                                          // No handheld yet.
        record.place(hand,p,1000);                                                              // Not recording: the file does not ask.
        assert(!record.wanted(1500) && record.stamp(1500,at));
        char text[ClientFile::lineRoom];ClientLine l;l.atMs=1500;l.row=client(7,0x51,1);
        assert(lookout::manager::clientText(text,sizeof text,l,&at) && std::string(text)=="1500,client,02:00:00:00:00:51,0,02:00:5E:00:00:01,,-61,36,3,0.500000,-0.250000\n");
        assert(!record.stamp(1000+lookout::manager::Record::placeGoodMs+1,at));                 // Too old: a row then has none.
    }
    {   // The card's half: rows gathered and written together, counted when the card took them.
        char room[200];ClientFile file(room,sizeof room);std::string card;bool taking=true;unsigned writes=0;
        const auto write=[&](const char* text,std::size_t length){++writes;if(taking)card.append(text,length);return taking;};
        skateboard::core::wigle::Stamp at;at.latitude=0.5;at.longitude=-0.25;
        ClientLine a;a.atMs=1;a.row=client(7,0x51,1);ClientLine b;b.atMs=2;b.probe=1;b.row=probe(9,0x61,"MADE UP NET");
        assert(file.flush(write) && !writes && !file.waiting());                               // Nothing waiting: the card is not asked.
        assert(file.add(a,&at,write) && file.add(b,nullptr,write) && file.waiting());
        assert(!writes && card.empty() && !file.counts().clients && !file.counts().probes);    // Waiting is not written.
        assert(file.flush(write) && writes==1 && !file.waiting());
        assert(file.counts().clients==1 && file.counts().probes==1 && file.counts().placed==1 && file.counts().bytes==card.size() && !file.counts().refused);
        assert(card=="1,client,02:00:00:00:00:51,0,02:00:5E:00:00:01,,-61,36,3,0.500000,-0.250000\n"
                     "2,probe,06:00:00:00:00:61,1,,\"MADE UP NET\",-70,,1,,\n");
        // A full piece goes to the card before the next row, and whole rows only.
        card.clear();
        assert(file.add(a,&at,write) && file.add(a,&at,write) && writes==1);
        assert(file.add(a,&at,write) && writes==2 && card.size()==2*76 && card.back()=='\n');      // Two rows of 76 in a piece of 200.
        assert(file.flush(write) && file.counts().clients==4 && file.counts().placed==4);
        // The card refuses: what waited is lost and counted so, and the next rows start a clean piece.
        taking=false;card.clear();
        assert(file.add(a,&at,write) && file.add(b,nullptr,write) && !file.flush(write) && !file.waiting());
        assert(file.counts().refused==2 && file.counts().clients==4 && file.counts().probes==1);
        taking=true;
        assert(file.add(b,nullptr,write) && file.flush(write) && card=="2,probe,06:00:00:00:00:61,1,,\"MADE UP NET\",-70,,1,,\n");
        assert(file.counts().probes==2 && file.counts().refused==2);
        file.turnedAway();assert(file.counts().refused==3);                                     // No file to go to.
        // No memory for the piece: every row is refused, and the card never asked.
        ClientFile none(nullptr,4096);writes=0;
        assert(!none.add(a,&at,write) && none.counts().refused==1 && !writes && none.flush(write));
    }
    std::puts("manager clients: handed on once a device and its name, tried again without room; the handheld's rows, written when the card took them");
    return 0;
}
