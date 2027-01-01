// The phone link on a board that manages nodes (src/manager_phone.h), on the desk: what a pass's networks
// and devices become for the phone, what waits and when, each once for a connection, and the counts line,
// which is the handheld's BRIDGE line under the board's own word. Then the whole desk half of the way: a
// node's frames through the board's passes (src/manager_feed.h) to the lines the phone is sent (the kit's
// ghostlink.h). Made-up networks and devices, locally administered addresses. No radio and no phone.
#include "manager_feed.h"
#include "manager_phone.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
namespace link=skateboard::core::nodelink;
namespace wire=skateboard::core::ghostlink;
using lookout::manager::PhoneLink;
using Small=lookout::manager::PhoneLines<8,8,64,64>;
namespace {
lookout::NetworkTracker::Sighting network(uint8_t last,const char* name,uint8_t security=1) {
    lookout::NetworkTracker::Sighting s{};
    s.bssid[0]=0x02;s.bssid[5]=last;s.name=name;s.channel=6;s.widthMhz=20;s.security=security;s.signal=-60;
    return s;
}
lookout::DeviceTracker::Sighting device(uint8_t last,const char* name,int8_t signal=-70) {
    lookout::DeviceTracker::Sighting s{};
    s.address[0]=0x06;s.address[5]=last;s.name=name;s.randomAddress=true;s.company=skateboard::core::noCompany;s.signal=signal;
    return s;
}
PhoneLink linked(bool connected,uint32_t connections,bool bluetoothOnly=false) {
    PhoneLink l;l.available=true;l.enabled=true;l.connected=connected;l.streaming=connected;l.connections=connections;l.bluetoothOnly=bluetoothOnly;
    return l;
}
// The names of a counts line's fields, in order.
std::vector<std::string> names(const std::string& line) {
    std::vector<std::string> out;std::stringstream in(line);std::string field;
    while(std::getline(in,field,','))if(const auto eq=field.find('=');eq!=std::string::npos)out.push_back(field.substr(0,eq));
    return out;
}
// For the whole way: the board's passes hand each to these, as the board's firmware does.
Small* wired=nullptr;
void passNetworks(const lookout::NetworkTracker::Sighting* heard,std::size_t count,uint32_t now) {wired->networks(heard,count,now);}
void passDevices(const lookout::DeviceTracker::Sighting* heard,std::size_t count,uint32_t now) {wired->devices(heard,count,now);}
}
int main() {
    {   // One network, one device, as the phone's lines need them.
        const auto a=lookout::manager::phoneNetwork(network(0x11,"MADE UP NET",1),4000);
        assert(a.mac[0]==0x02 && a.mac[5]==0x11 && !std::strcmp(a.ssid,"MADE UP NET") && a.rssi==-60 && a.channel==6 && a.at==4000 && !a.hidden);
        assert(!std::strcmp(a.auth,"WPA2"));
        const char* words[]={"OPEN","WPA2","WPA3","WPA","WEP"};                  // The handheld's words, by the number a node gives.
        for(uint8_t s=0;s<5;++s)assert(!std::strcmp(lookout::manager::phoneNetwork(network(1,"X",s),0).auth,words[s]));
        assert(!std::strcmp(lookout::manager::phoneNetwork(network(1,"X",7),0).auth,"WPA3"));   // A number past the words still gives one of them.
        assert(lookout::manager::phoneNetwork(network(2,nullptr),0).hidden && lookout::manager::phoneNetwork(network(2,""),0).hidden);
        wire::Bt b;
        auto heard=device(0x21,"Made Up Tag");heard.company=0x1234;heard.connectable=true;
        assert(lookout::manager::phoneDevice(heard,5000,b));
        assert(b.mac[0]==0x06 && b.mac[5]==0x21 && !std::strcmp(b.name,"Made Up Tag") && b.random && b.rssi==-70 && b.at==5000 && b.hasCompany && b.company==0x1234 && b.connectable);
        assert(lookout::manager::phoneDevice(device(0x22,nullptr),0,b) && !b.name[0] && !b.hasCompany && !b.connectable);
        assert(!lookout::manager::phoneDevice(device(0x23,"NO STRENGTH",127),0,b));  // Heard without a strength: not sent.
        PhoneLink l;assert(lookout::manager::phoneState(l)==0);
        l.enabled=true;assert(lookout::manager::phoneState(l)==1);
        l.connected=true;assert(lookout::manager::phoneState(l)==2);
        l.streaming=true;assert(lookout::manager::phoneState(l)==3);
    }
    {   // What waits, and when.
        auto owned=std::make_unique<Small>();Small& phone=*owned;wire::Ap ap;wire::Bt bt;uint32_t cursor=0;
        const lookout::NetworkTracker::Sighting nets[3]={network(1,"A"),network(2,"B"),network(3,"C")};
        const lookout::DeviceTracker::Sighting devs[2]={device(1,"T1"),device(2,"T2")};
        // The bridge switched off: nothing is taken in.
        phone.networks(nets,3,1000);phone.devices(devs,2,1000);
        assert(phone.passes()==0 && phone.nextNetwork(cursor,ap,1000)==-1 && phone.nextDevice(bt,1000)==0);
        // On, and no phone yet: networks wait for one, Bluetooth devices do not.
        phone.link(linked(false,0));
        phone.networks(nets,3,2000);phone.devices(devs,2,2000);
        assert(phone.passes()==1 && phone.nextDevice(bt,2000)==0);
        // A phone: it has had nothing, and takes each network once a round, in the order heard.
        phone.link(linked(true,1));
        phone.devices(devs,2,2100);
        cursor=0;
        for(uint8_t i=1;i<=3;++i)assert(phone.nextNetwork(cursor,ap,2200)==1 && ap.mac[5]==i);
        assert(phone.nextNetwork(cursor,ap,2200)==-1);
        assert(phone.nextDevice(bt,2200)==1 && bt.mac[5]==1 && phone.nextDevice(bt,2200)==1 && bt.mac[5]==2 && phone.nextDevice(bt,2200)==0);
        // Heard again: a device the phone has had does not wait again, and a new network goes before a repeat.
        const lookout::NetworkTracker::Sighting more[3]={network(1,"A"),network(2,"B"),network(9,"NEW")};
        phone.networks(more,3,4000);phone.devices(devs,2,4000);
        assert(phone.nextDevice(bt,4100)==0);
        cursor=0;assert(phone.nextNetwork(cursor,ap,4100)==1 && ap.mac[5]==9);
        // The same phone again, or another: everything is new to it.
        phone.link(linked(true,2));
        phone.devices(devs,2,6000);
        assert(phone.nextDevice(bt,6100)==1 && bt.mac[5]==1);
        // Bluetooth only: each device again every window of ten seconds.
        phone.link(linked(true,2,true));
        phone.devices(devs,2,7000);                               // The switch: a window begins, nothing sent in it.
        assert(phone.nextDevice(bt,7100)==1 && phone.nextDevice(bt,7100)==1 && phone.nextDevice(bt,7100)==0);
        phone.devices(devs,2,9000);assert(phone.nextDevice(bt,9100)==0);            // In the same window: had.
        phone.devices(devs,2,17000);assert(phone.nextDevice(bt,17100)==1);          // The next window.
        // The phone gone: Bluetooth devices stop waiting, networks go on.
        phone.link(linked(false,2));
        const lookout::DeviceTracker::Sighting late[1]={device(7,"T7")};
        phone.devices(late,1,18000);phone.link(linked(true,2));assert(phone.nextDevice(bt,18100)==1 && bt.mac[5]==2 && phone.nextDevice(bt,18100)==0);
        // Biscuit beginning another scan on the same connection: everything is new to it again, once.
        phone.devices(late,1,18200);assert(phone.nextDevice(bt,18300)==1 && bt.mac[5]==7);
        phone.devices(late,1,18320);assert(phone.nextDevice(bt,18340)==0);
        PhoneLink again=linked(true,2);again.runs=1;phone.link(again);
        phone.devices(late,1,18400);phone.link(again);assert(phone.nextDevice(bt,18500)==1 && phone.nextDevice(bt,18500)==0);
        // To Biscuit each device goes again every window while networks flow too.
        again.bluetoothAgain=true;phone.link(again);
        phone.devices(late,1,19000);assert(phone.nextDevice(bt,19100)==1 && phone.nextDevice(bt,19100)==0);
        phone.devices(late,1,24000);assert(phone.nextDevice(bt,24100)==0);
        phone.devices(late,1,29000);assert(phone.nextDevice(bt,29100)==1 && phone.nextDevice(bt,29100)==0);
    }
    {   // Heard by Bluetooth Classic alone: only once the application asked, with what it says it is.
        auto owned=std::make_unique<Small>();Small& phone=*owned;wire::Bt bt;
        PhoneLink l=linked(true,1);phone.link(l);
        auto c=device(0x61,"MADE UP");c.classic=true;c.lowEnergy=false;c.randomAddress=false;c.deviceClass=0x240418;
        const lookout::DeviceTracker::Sighting one[1]={c};
        phone.devices(one,1,1000);assert(!phone.nextDevice(bt,1100));
        l.classicAsked=true;phone.link(l);phone.devices(one,1,2000);
        assert(phone.nextDevice(bt,2100)==1 && bt.classic && bt.deviceClass==0x240418 && !phone.nextDevice(bt,2100));   // Left out before, and not taken as had.
        phone.devices(one,1,3000);assert(!phone.nextDevice(bt,3100));                                                // Once for a connection.
        auto both=device(0x62,"BOTH");both.classic=true;const lookout::DeviceTracker::Sighting two[1]={both};
        phone.devices(two,1,4000);assert(phone.nextDevice(bt,4100)==1 && !bt.classic);                                // On low energy too: as that.
        auto none=device(0x63,"");none.classic=true;none.lowEnergy=false;const lookout::DeviceTracker::Sighting three[1]={none};
        phone.devices(three,1,5000);auto later=none;later.lowEnergy=true;const lookout::DeviceTracker::Sighting four[1]={later};
        phone.devices(four,1,5100);assert(phone.nextDevice(bt,5200)==1 && !bt.classic);                               // Waiting as Classic, then heard on low energy.
        l=linked(true,2);phone.link(l);phone.devices(one,1,6000);assert(!phone.nextDevice(bt,6100));                   // Connected again: to be asked again.
    }
    {   // The counts line: the handheld's, name for name and in its order, then this board's two.
        auto owned=std::make_unique<Small>();Small& phone=*owned;wire::Ap ap;uint32_t cursor=0;
        PhoneLink l=linked(true,1);l.sent=3;l.sentBt=2;l.queued=4;l.txRetries=5;l.txHeld=6;l.rxDrops=7;l.disconnects=8;l.lastDisconnectReason=531;l.signal=-58;l.interval=24;
        phone.link(l);
        lookout::NetworkTracker::Sighting nets[8];
        for(uint8_t i=0;i<8;++i)nets[i]=network(i,"N");
        phone.networks(nets,8,1000);
        for(int i=0;i<8;++i)assert(phone.nextNetwork(cursor,ap,1100)==1);
        phone.networks(nets,8,2000);                              // The waiting batch full of what the phone has had.
        const lookout::NetworkTracker::Sighting fresh[1]={network(100,"NEW")};
        phone.networks(fresh,1,2100);                             // A new one takes a repeat's place.
        char text[768];
        const std::size_t size=phone.line(text,sizeof text,l,1234);
        assert(size && text[size-1]=='\n' && !std::strncmp(text,"S31BRIDGE,available=1,connected=1,streaming=1,sent=3,queued=4,rx_drops=7,tx_retries=5,tx_held=6,connects=1,disconnects=8,last_reason=531,",137));
        const std::string said(text,size-1);
        assert(said.find(",networks_held=8,feed_over=1,feed_over_new=0,feed_replaced=1,feed_stale=0,feed_given=8,feed_new=8,feed_room=8,")!=std::string::npos);
        assert(said.find(",bt_sent=2,bt_held=0,")!=std::string::npos && said.find(",bt_only=0,bt_windows=0,phone_dbm=-58,interval=24,passes=3,pass_us_max=1234")!=std::string::npos);
        l.connected=false;phone.line(text,sizeof text,l);assert(std::string(text).find(",interval=0,")!=std::string::npos);    // No link, no interval.
        char small[40];assert(phone.line(small,sizeof small,l)==0 && !small[0]);                                               // No room: nothing, not a cut line.
        // The handheld's own line, read from its firmware: the same names in the same order.
        std::ifstream file("firmware/ws_c5_35/src/main.cpp");std::stringstream whole;whole<<file.rdbuf();const std::string source=whole.str();
        const auto at=source.find("\"BRIDGE,available=");assert(at!=std::string::npos);
        const auto theirs=names(source.substr(at+1,source.find("\\n\"",at)-at-1));
        auto mine=names(said);
        assert(theirs.size()==30 && mine.size()==theirs.size()+2 && mine[mine.size()-2]=="passes" && mine.back()=="pass_us_max");
        mine.resize(theirs.size());assert(mine==theirs);
        for(char c:said)assert(c!=':');                           // Counts only: nothing shaped like an address.
    }
    {   // The whole desk half: a node's frames, the board's passes, the lines the phone is sent.
        auto wifi=std::make_unique<lookout::NetworkTracker>();auto ble=std::make_unique<lookout::DeviceTracker>();
        auto feed=std::make_unique<lookout::manager::Feed>(*wifi,*ble);auto owned=std::make_unique<Small>();wired=owned.get();
        feed->beforePass(passNetworks);feed->beforeDevices(passDevices);
        wired->link(linked(true,1));
        const uint8_t node[3]{0x02,0xB0,0x01};uint8_t frame[250];
        link::ReportWriter report(frame,sizeof frame);assert(report.begin(0,node,1));
        for(int i=0;i<3;++i){link::Network n;n.bssid[0]=0x02;n.bssid[5]=static_cast<uint8_t>(0x40+i);n.channel=static_cast<uint8_t>(i?36:11);n.security=i?2:0;n.signal=-61;std::snprintf(n.name,sizeof n.name,"MADE UP %d",i);assert(report.add(n));}
        assert(feed->take(frame,report.size(),0));
        link::BluetoothWriter blue(frame,sizeof frame);assert(blue.begin(0,node));
        {skateboard::core::BleHeard d;d.address[0]=0x06;d.address[5]=0x51;d.signal=-72;d.company=76;d.randomAddress=true;std::snprintf(d.name,sizeof d.name,"MADE UP TAG");assert(blue.add(d));}
        assert(feed->take(frame,blue.size(),0));
        skateboard::core::BleHeard own;own.address[0]=0x06;own.address[5]=0x52;own.signal=-80;own.randomAddress=true;feed->heard(own);   // One the board's own radio heard.
        assert(feed->step(2000) && wired->passes()==1);
        uint32_t cursor=0;wire::Ap ap;char line[wire::MAX_LINE];std::string sent;
        while(wired->nextNetwork(cursor,ap,2100)==1){assert(wire::apLine(line,sizeof line,ap));sent+=line;}
        assert(sent.find("WD:AP ts=2000 bssid=02:00:00:00:00:40 ssid_hex=4d41444520555020 30 rssi=-61 ch=11 auth=OPEN hidden=0\n")==std::string::npos);   // Hex has no spaces.
        assert(sent.find("WD:AP ts=2000 bssid=02:00:00:00:00:40 ssid_hex=4d4144452055502030 rssi=-61 ch=11 auth=OPEN hidden=0\n")!=std::string::npos);
        assert(sent.find("bssid=02:00:00:00:00:41 ssid_hex=4d4144452055502031 rssi=-61 ch=36 auth=WPA3 hidden=0\n")!=std::string::npos);
        wire::Bt bt;sent.clear();
        while(wired->nextDevice(bt,2100)==1){assert(wire::btLine(line,sizeof line,bt));sent+=line;}
        assert(sent.find("WD:BT ts=2000 mac=06:00:00:00:00:51 type=random rssi=-72 name_hex=4d41444520555020544147 mfg=004C conn=0\n")!=std::string::npos);
        assert(sent.find("mac=06:00:00:00:00:52 type=random rssi=-80 name_hex= mfg= conn=0\n")!=std::string::npos);
        // The lists the pages show took the same pass: the phone's share costs them nothing.
        const auto networks=wifi->store().acquire();const auto devices=ble->store().acquire();
        assert(networks && networks->count==3 && devices && devices->count==2);
    }
    std::puts("manager phone test passed: a pass's rows as the phone's lines, what waits and when, the handheld's counts by name");
    return 0;
}
