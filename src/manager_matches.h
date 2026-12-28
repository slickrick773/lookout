// A match for the card, on a board that keeps its own log (firmware/s31_43c_manager): one row of the same
// columns the handheld's match log has, so one reader takes both. The place is the handheld's last word of
// where it is, when there is one. The row holds an address, by the owner's choice for the card: it goes to the
// card and nowhere else.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
namespace lookout::manager::matches {
inline constexpr char header[]="ms,radio,list,tier,address,name,channel_or_maker,dbm,lat,lon\n";
inline constexpr std::size_t rowRoom=160;
struct Row {
    uint32_t ms=0;                 // The board's uptime when the row was made.
    const char* radio="";          // "WIFI", "BLE" or "BT CLASSIC".
    const char* label="";          // The list's own word for what matched.
    bool alert=false,warn=false;   // Not an alert: a row marked only. An alert of the lower level: a warn.
    uint8_t address[6]{};
    const char* name="";
    const char* detail="";         // A network's channel, a Bluetooth device's maker number.
    int dbm=0;
    bool placed=false;double latitude=0,longitude=0;
};
// The row's text with its line end; 0 when it does not fit. A name is cut to twelve characters, and anything
// that would break a column is made an underscore, as on the handheld.
inline std::size_t line(char* out,std::size_t room,const Row& r) {
    char clean[13];std::size_t n=0;
    for(;r.name[n] && n<sizeof clean-1;++n){const char c=r.name[n];clean[n]=c<32 || c>126 || c==',' || c=='"'?'_':c;}
    clean[n]=0;
    char where[28];
    if(r.placed)std::snprintf(where,sizeof where,"%.6f,%.6f",r.latitude,r.longitude);else std::snprintf(where,sizeof where,",");
    const int length=std::snprintf(out,room,"%lu,%s,%s,%s,%02X:%02X:%02X:%02X:%02X:%02X,%s,%s,%d,%s\n",static_cast<unsigned long>(r.ms),r.radio,r.label,
                                   !r.alert?"CORROBORATE":r.warn?"WARN":"ALERT",r.address[0],r.address[1],r.address[2],r.address[3],r.address[4],r.address[5],
                                   clean,r.detail,r.dbm,where);
    return length>0 && static_cast<std::size_t>(length)<room?static_cast<std::size_t>(length):0;
}
} // namespace lookout::manager::matches
