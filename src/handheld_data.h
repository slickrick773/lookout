#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
// Mock data for the handheld's alerts, Zigbee, sessions, status and files
// pages: static tables of made-up entries. Nothing here was received, logged
// or stored by a device. A product replaces each table with its own.
namespace lookout::mock {

struct Alert {
    const char* kind;       // What sort of thing it is.
    const char* name;
    uint8_t evidence;       // 0 low, 1 medium, 2 high.
    int8_t signal;          // dBm.
    const char* why;        // What matched.
    uint16_t firstMinutes;
    bool drone;             // Carries broadcast identity fields.
};
inline constexpr std::array<Alert,6> alerts{{
    {"CAMERA",  "CAM 02",   2,-58,"MAKER AND NAME", 1,false},
    {"TRACKER", "TAG 04",   2,-49,"FOLLOWING 12 min",12,false},
    {"BODY CAM","BODY 01",  1,-71,"MAKER",          3,false},
    {"DRONE ID","DRONE 07", 2,-66,"BROADCAST ID",   2,true},
    {"SKIMMER", "READER 3", 0,-80,"NAME PATTERN",   9,false},
    {"CAMERA",  "CAM 05",   1,-84,"MAKER",         21,false},
}};
// Names on the watch list to start with.
inline constexpr std::array<const char*,3> watched{{"TAG 04","VAN 7","CAM 02"}};

struct ZigbeeDevice {
    uint16_t address,network;
    uint8_t channel;
    int8_t signal;
    const char* role;
    const char* shortRole;  // For a list column.
};
inline constexpr std::array<ZigbeeDevice,6> zigbee{{
    {0x0000,0x1A62,15,-44,"COORDINATOR","COORD"},
    {0x4F2A,0x1A62,15,-52,"ROUTER","ROUTER"},
    {0x7D9C,0x1A62,15,-61,"END DEVICE","END"},
    {0x0000,0xB3E0,20,-67,"COORDINATOR","COORD"},
    {0x94D5,0xB3E0,20,-73,"END DEVICE","END"},
    {0xAB0E,0x55C1,25,-85,"ROUTER","ROUTER"},
}};

struct Session {
    const char* name;
    const char* date;       // A made-up day.
    uint16_t networks,ble,minutes;
    uint8_t uploaded;       // 0 no, 1 queued, 2 done.
};
inline constexpr std::array<Session,5> sessions{{
    {"RUN 05","NOV 10",412,131,48,0},
    {"RUN 04","NOV 09",288, 97,31,2},
    {"RUN 03","NOV 07",903,340,95,2},
    {"RUN 02","NOV 04",156, 44,17,1},
    {"RUN 01","NOV 02", 77, 20, 9,2},
}};
inline constexpr std::array<const char*,3> services{{"WIGLE","WDG WARS","WARDRIFT"}};
// The phone bridges on offer; at most one is on.
inline constexpr std::array<const char*,2> bridges{{"WARDRIVEGO","BISCUIT"}};

struct LogLine {
    const char* time;
    uint8_t level;          // 0 info, 1 warning, 2 error.
    const char* message;
};
// Newest first.
inline constexpr std::array<LogLine,12> logs{{
    {"09:21",0,"SESSION SAVED"},   {"09:20",1,"GPS FIX LOST"},   {"09:14",0,"GPS FIX"},
    {"09:13",0,"NODE 3 JOINED"},   {"09:12",2,"CARD WRITE"},     {"09:12",0,"SESSION START"},
    {"09:10",1,"NODE 7 STALE"},    {"09:08",0,"BRIDGE LINKED"},  {"09:07",0,"WIFI READY"},
    {"09:07",0,"BLE READY"},       {"09:06",0,"CARD MOUNTED"},   {"09:06",0,"BOOT"},
}};

struct File {
    const char* name;
    uint16_t kilobytes;
    const char* date;
    uint8_t uploaded;       // 0 no, 1 queued, 2 done.
};
struct Folder {
    const char* name;
    std::array<File,4> files;
};
inline constexpr std::array<Folder,3> folders{{
    {"WARDRIVE",{{{"LOG-05.CSV",812,"NOV 10",0},{"LOG-04.CSV",540,"NOV 09",2},{"LOG-03.CSV",1730,"NOV 07",2},{"LOG-02.CSV",301,"NOV 04",1}}}},
    {"CAPTURES",{{{"CAP-03.PCAP",2210,"NOV 10",0},{"CAP-02.PCAP",96,"NOV 08",0},{"CAP-01.PCAP",1404,"NOV 05",0},{"RUN-01.PCAP",22,"NOV 05",0}}}},
    {"TRACKS",  {{{"TRK-05.GPX",64,"NOV 10",0},{"TRK-04.GPX",41,"NOV 09",0},{"TRK-03.GPX",120,"NOV 07",0},{"TRK-02.GPX",23,"NOV 04",0}}}},
}};
inline constexpr uint32_t cardKilobytes=15'500'000;   // The card's size, for the storage line.
}
