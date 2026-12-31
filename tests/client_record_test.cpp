// The clients and probes file: a line has as many fields as the header names, a name with a
// comma or a quote stays one field, and a row is written once until its device or name changes.
#include "client_record.h"
#include <cassert>
#include <cstdio>
#include <string>
static int fields(const std::string& line) {            // Commas outside quotes.
    int n=1;bool quoted=false;
    for(char c:line){if(c=='"')quoted=!quoted;else if(c==',' && !quoted)++n;}
    return n;
}
int main() {
    using lookout::ClientRecord;using skateboard::core::DeviceRow;
    char line[160];
    DeviceRow client{};client.id=7;const uint8_t device[6]={0x02,0,0,0,0,0x51},ap[6]={0x02,0,0x5E,0,0,1};
    std::memcpy(client.address,device,6);skateboard::core::clientNetworkName(client.name,ap);client.random=1;client.signal=-61;client.service=36;client.timesSeen=3;
    std::size_t n=ClientRecord::format(line,sizeof line,90500,false,client,"0.500000,-0.250000");
    assert(n && std::string(line)=="90500,client,02:00:00:00:00:51,1,02:00:5E:00:00:01,,-61,36,3,0.500000,-0.250000\n");
    const std::string header=ClientRecord::header;
    assert(fields(header)==11 && fields(line)==11 && header.back()=='\n');
    DeviceRow probe{};probe.id=9;std::memcpy(probe.address,device,6);std::snprintf(probe.name,sizeof probe.name,"A,\"B\" net");probe.signal=-70;probe.timesSeen=1;
    n=ClientRecord::format(line,sizeof line,91000,true,probe,",");
    assert(n && std::string(line)=="91000,probe,02:00:00:00:00:51,0,,\"A,\"\"B\"\" net\",-70,,1,,\n" && fields(line)==11);
    probe.name[0]=0;n=ClientRecord::format(line,sizeof line,91000,true,probe,nullptr);          // Asked for any network.
    assert(n && std::string(line)=="91000,probe,02:00:00:00:00:51,0,,\"\",-70,,1,,\n" && fields(line)==11);
    std::snprintf(probe.name,sizeof probe.name,"A\r\nB\t\x7F\xC3");                                  // From the air by way of a node: no line's end gets into the file.
    n=ClientRecord::format(line,sizeof line,91000,true,probe,nullptr);
    assert(n && std::string(line)=="91000,probe,02:00:00:00:00:51,0,,\"A__B___\",-70,,1,,\n");
    // The largest line fits; too little room gives nothing, not half a line.
    DeviceRow big{};big.id=1;std::memset(big.address,0xFF,6);std::memset(big.name,'"',12);big.signal=-128;big.timesSeen=0xFFFF;big.random=1;
    assert(ClientRecord::format(line,sizeof line,0xFFFFFFFFu,true,big,"-89.123456" ",-179.123456") && fields(line)==11);
    assert(ClientRecord::format(line,40,0xFFFFFFFFu,true,big,",")==0);
    // Marks: once for a device under one name; again when the name changes or the slot changes hands.
    static lookout::ClientMarks marks;
    assert(marks.due(0,client));marks.wrote(0,client);assert(!marks.due(0,client));
    client.signal=-40;client.timesSeen=9;assert(!marks.due(0,client));                          // Only the device and the name count.
    const uint8_t other[6]={0x02,0,0x5E,0,0,2};skateboard::core::clientNetworkName(client.name,other);
    assert(marks.due(0,client));marks.wrote(0,client);assert(!marks.due(0,client));
    client.id=8;assert(marks.due(0,client));
    assert(!marks.due(skateboard::core::deviceCapacity,client));                                // No such slot: never due.
    std::printf("client record: 11 fields under their header; written once until the device or the name changes\n");
}
