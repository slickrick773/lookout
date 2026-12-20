#pragma once
// The time zones SETTINGS offers, and a time as the holder's own clocks have it.
//
// For the screen only. The board's clock, the card's file dates and every time written to a file
// stay UTC: the services that take the recordings expect it, and a drive across a zone's border
// keeps one clock.
//
// The rules are those in force in 2026. A country that changes its law needs a new build.
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace lookout::clocks {

enum class Summer : uint8_t {
    None,
    NorthAmerica,     // Second Sunday of March, 02:00 by its winter clock, to the first of November, 02:00 by its summer one.
    Europe,           // Last Sunday of March to the last of October, 01:00 UTC both.
    Australia,        // First Sunday of October, 02:00 by its winter clock, to the first of April, 03:00 by its summer one.
    NewZealand,       // Last Sunday of September to the first of April, at the same hours.
};
// `id` is what is saved: it stays with its place however this list is ordered, and is never given again.
struct Zone {uint8_t id;const char* label;const char* where;int16_t minutes;Summer summer;};
inline constexpr Zone zones[]={
    {0,"UTC","AS THE FILES HAVE IT",0,Summer::None},
    {1,"HAWAII","HONOLULU",-600,Summer::None},
    {2,"ALASKA","ANCHORAGE",-540,Summer::NorthAmerica},
    {3,"PACIFIC","LOS ANGELES, SEATTLE",-480,Summer::NorthAmerica},
    {4,"ARIZONA","PHOENIX. NO SUMMER TIME",-420,Summer::None},
    {5,"MOUNTAIN","DENVER, SALT LAKE CITY",-420,Summer::NorthAmerica},
    {6,"CENTRAL","CHICAGO, DALLAS",-360,Summer::NorthAmerica},
    {7,"MEXICO","MEXICO CITY",-360,Summer::None},
    {8,"EASTERN","NEW YORK, MIAMI, TORONTO",-300,Summer::NorthAmerica},
    {9,"ATLANTIC","HALIFAX",-240,Summer::NorthAmerica},
    {10,"PUERTO RICO","SAN JUAN",-240,Summer::None},
    {11,"ST JOHNS","NEWFOUNDLAND",-210,Summer::NorthAmerica},
    {12,"BRAZIL","SAO PAULO, RIO",-180,Summer::None},
    {13,"UK + IRELAND","LONDON, DUBLIN, LISBON",0,Summer::Europe},
    {14,"EUROPE","PARIS, BERLIN, ROME",60,Summer::Europe},
    {15,"EAST EUROPE","ATHENS, HELSINKI, KYIV",120,Summer::Europe},
    {16,"SOUTH AFRICA","JOHANNESBURG",120,Summer::None},
    {17,"ISTANBUL","ALSO MOSCOW, NAIROBI",180,Summer::None},
    {18,"GULF","DUBAI",240,Summer::None},
    {19,"INDIA","DELHI, MUMBAI",330,Summer::None},
    {20,"BANGKOK","ALSO HANOI, JAKARTA",420,Summer::None},
    {21,"SINGAPORE","ALSO PERTH, MANILA, BEIJING",480,Summer::None},
    {22,"JAPAN","TOKYO. ALSO SEOUL",540,Summer::None},
    {23,"ADELAIDE","SOUTH AUSTRALIA",570,Summer::Australia},
    {24,"BRISBANE","QUEENSLAND",600,Summer::None},
    {25,"SYDNEY","ALSO MELBOURNE, HOBART",600,Summer::Australia},
    {26,"NEW ZEALAND","AUCKLAND",720,Summer::NewZealand},
};
inline constexpr std::size_t count=sizeof zones/sizeof zones[0];
// One this build does not know reads as UTC.
inline const Zone& zone(uint8_t id) {for(const auto& z:zones)if(z.id==id)return z;return zones[0];}

struct Civil {int year,month,day,hour,minute;};
// Days since 1970-01-01, for years after it.
inline int64_t dayNumber(int year,int month,int day) {
    static constexpr int before[]={0,31,59,90,120,151,181,212,243,273,304,334};
    const int y=year-1;
    const bool leap=(year%4==0 && year%100!=0) || year%400==0;
    return int64_t(y)*365+y/4-y/100+y/400-719162+before[month-1]+(leap && month>2)+day-1;
}
inline int64_t seconds(const Civil& c) {return dayNumber(c.year,c.month,c.day)*86400+c.hour*3600+c.minute*60;}
inline Civil civil(int64_t at) {
    const int64_t day=at/86400;const int rest=static_cast<int>(at%86400);
    Civil c{1970,1,1,rest/3600,rest/60%60};
    c.year+=static_cast<int>(day/366);                       // Never past it; then up to the right one.
    while(dayNumber(c.year+1,1,1)<=day)++c.year;
    while(c.month<12 && dayNumber(c.year,c.month+1,1)<=day)++c.month;
    c.day=static_cast<int>(day-dayNumber(c.year,c.month,1))+1;
    return c;
}
// The nth Sunday of a month, or with 0 its last one. 1970-01-01 was a Thursday.
inline int64_t sunday(int year,int month,int nth) {
    if(!nth) {
        const int64_t last=(month==12?dayNumber(year+1,1,1):dayNumber(year,month+1,1))-1;
        return last-(last+4)%7;
    }
    const int64_t first=dayNumber(year,month,1);
    return first+(7-(first+4)%7)%7+7*(nth-1);
}
// Minutes ahead of UTC there at that moment.
inline int minutesAhead(const Zone& z,int64_t utc) {
    if(z.summer==Summer::None || utc<0)return z.minutes;
    const int year=civil(utc+z.minutes*60).year;
    const int64_t here=int64_t(z.minutes)*60;
    int64_t from=0,to=0;
    switch(z.summer) {
    case Summer::NorthAmerica: from=sunday(year,3,2)*86400+7200-here;to=sunday(year,11,1)*86400+3600-here;break;
    case Summer::Europe: from=sunday(year,3,0)*86400+3600;to=sunday(year,10,0)*86400+3600;break;
    case Summer::Australia: from=sunday(year,10,1)*86400+7200-here;to=sunday(year,4,1)*86400+7200-here;break;
    case Summer::NewZealand: from=sunday(year,9,0)*86400+7200-here;to=sunday(year,4,1)*86400+7200-here;break;
    default: break;
    }
    const bool on=from<to?utc>=from && utc<to:utc>=from || utc<to;      // In the south it spans the new year.
    return z.minutes+(on?60:0);
}
inline Civil local(uint8_t id,int64_t utc) {
    const int64_t at=utc+minutesAhead(zone(id),utc)*60;
    return civil(at<0?0:at);
}
// "2026-12-15 21:57" as the summaries have it. False for anything else.
inline bool parse(const char* text,Civil& c) {
    return text && std::sscanf(text,"%4d-%2d-%2d %2d:%2d",&c.year,&c.month,&c.day,&c.hour,&c.minute)==5 && c.year>=1970 &&
           c.month>=1 && c.month<=12 && c.day>=1 && c.day<=31 && c.hour>=0 && c.hour<24 && c.minute>=0 && c.minute<60;
}
// What follows a time on the screen: UTC is said, the holder's own time needs no word.
inline const char* suffix(uint8_t id) {return zone(id).id?"":" UTC";}

} // namespace lookout::clocks
