#pragma once

#include "skateboard/core/ghostlink.h"
#include <string_view>

// Phone BLE interoperability. The node radio protocol is independent.
namespace skateboard::core::biscuit {
enum class Action { Invalid, Unsupported, Start, Stop, TimeSync };
enum class Band { Both, Low, High };

struct Command {
    Action action = Action::Invalid;
    Band band = Band::Both;
    bool networks = true, bluetooth = false;   // What a Start asks for.
    char name[24]{};
};

inline Command parse(std::string_view input) {
    Command result;
    if(input.size()>ghostlink::MAX_CMD)return result;
    while(!input.empty() && (input.back()=='\n' || input.back()=='\r'))input.remove_suffix(1);
    for(unsigned char c:input)if(c<32 || c>126)return result;
    if(input.substr(0,10)=="TIME:SYNC:") {
        if(input.size()>10)result.action=Action::TimeSync;
        return result;
    }
    if(input.substr(0,4)!="CMD:")return result;
    input.remove_prefix(4);
    const auto name=input.substr(0,input.find(':'));
    if(name.empty() || name.size()>=sizeof result.name)return result;
    for(char c:name)if(!((c>='a' && c<='z') || (c>='0' && c<='9')))return result;
    name.copy(result.name,name.size());
    const auto rest=input.substr(name.size());
    // Everything; networks alone, of both bands or one; Bluetooth alone. A Bluetooth scan for one kind of
    // device is refused: what goes to the phone is every device heard. `btflockwardrive` wants Flock cameras
    // too, in a record of their own that is not sent.
    if(name=="wardriveall"){result.action=Action::Start;result.bluetooth=true;}
    else if(name=="scanap")result.action=Action::Start;
    else if(name=="btwardrive" || name=="btflockwardrive" || (name=="sniffbt" && (rest.empty() || rest==":" || rest==":type=all"))) {
        result.action=Action::Start;result.networks=false;result.bluetooth=true;
    }
    else if(name=="wardrive"){result.action=Action::Start;result.band=Band::Low;}
    else if(name=="wardrive5g"){result.action=Action::Start;result.band=Band::High;}
    else if(name=="stopscan")result.action=Action::Stop;
    else result.action=Action::Unsupported;
    return result;
}

inline bool allows(Band band,uint8_t channel) {
    if(!channel)return false;
    return band==Band::Both || (band==Band::Low)==(channel<=14);
}

inline const char* authToken(const char* auth) {
    if(!auth)return "[UNKNOWN]";
    const std::string_view token(auth);
    if(token=="OPEN")return "[OPEN]";
    if(token=="WEP")return "[WEP]";
    if(token=="WPA")return "[WPA_PSK]";
    if(token=="WPA2")return "[WPA2_PSK]";
    if(token=="WPA3")return "[WPA3_PSK]";
    if(token=="WPA2_WPA3")return "[WPA2_WPA3_PSK]";
    return "[UNKNOWN]";
}

inline size_t apLine(char* out,size_t cap,const ghostlink::Ap& ap) {
    char name[sizeof ap.ssid]{};
    for(size_t i=0;i+1<sizeof name && ap.ssid[i];++i) {
        const auto c=static_cast<unsigned char>(ap.ssid[i]);
        name[i]=c<32 || c==127 || c==','?'_':ap.ssid[i];
    }
    const int n=snprintf(out,cap,"DATA:AP:%s,%02X:%02X:%02X:%02X:%02X:%02X,%u,%d,%s\n",
                         name,unsigned(ap.mac[0]),unsigned(ap.mac[1]),unsigned(ap.mac[2]),
                         unsigned(ap.mac[3]),unsigned(ap.mac[4]),unsigned(ap.mac[5]),
                         unsigned(ap.channel),int(ap.rssi),authToken(ap.auth));
    if(n>=0 && size_t(n)<cap)return size_t(n);
    if(cap)out[0]=0;
    return 0;
}

// One Bluetooth device. Its last field is the type, `BLE` or `Classic`, as Biscuit's own integration pages give it
// (codehedge.github.io/Biscuit-Wiki, read January 1, 2027). The record has no place for the maker, the kind of address or whether it connects.
inline size_t btLine(char* out,size_t cap,const ghostlink::Bt& bt) {
    char name[sizeof bt.name+1]{};
    for(size_t i=0;i<sizeof bt.name && bt.name[i];++i) {
        const auto c=static_cast<unsigned char>(bt.name[i]);
        name[i]=c<32 || c==127 || c==','?'_':bt.name[i];
    }
    const int n=snprintf(out,cap,"DATA:BT:%s,%02X:%02X:%02X:%02X:%02X:%02X,%d,%s\n",
                         name,unsigned(bt.mac[0]),unsigned(bt.mac[1]),unsigned(bt.mac[2]),
                         unsigned(bt.mac[3]),unsigned(bt.mac[4]),unsigned(bt.mac[5]),int(bt.rssi),bt.classic?"Classic":"BLE");
    if(n>=0 && size_t(n)<cap)return size_t(n);
    if(cap)out[0]=0;
    return 0;
}

// Biscuit notifications contain bytes from a newline-delimited record, with
// no GhostLink header. The sender advances the cursor only after acceptance.
inline size_t chunk(const ghostlink::Line& line,unsigned mtu,uint8_t* out,size_t cap) {
    if(line.offset>=line.len || mtu<=3)return 0;
    const auto count=std::min({size_t(mtu-3),cap,size_t(line.len-line.offset)});
    if(count)memcpy(out,line.text+line.offset,count);
    return count;
}
}
