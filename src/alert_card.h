#pragma once
// The page of one alert: a badge with a line drawing of the kind of thing it is, what that is in plain
// words, why it was listed, and its signal over the last minutes. Everything else is on the page behind DETAILS.
#include "lookout_themes.h"
#include "skateboard/badge.h"
#include "skateboard/heat.h"
#include "skateboard/views.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>

namespace lookout {
namespace emblem=skateboard::emblem;
// What a thing is, from the word an alert carries for it: its emblem, and a line for people. These say
// what such things are, never that this one was seen doing it.
struct ThingWords {const char* word;uint8_t emblem;const char* says;};
inline constexpr ThingWords thingWords[]={
    {"PLATE READER",emblem::Plate,"READS THE PLATES OF CARS THAT PASS IT"},
    {"FLOCK NAME",emblem::Plate,"NAMED LIKE A FLOCK PLATE READER"},
    {"FLOCK BATTERY",emblem::Plate,"MAY BE THE BATTERY OF A FLOCK PLATE READER"},
    {"FLOCK WI-FI",emblem::Plate,"ASKS FOR WI-FI AS FLOCK'S CAMERAS DO"},
    {"BODY CAM",emblem::Bodycam,"A POLICE BODY CAMERA, OR GEAR BY ITS MAKER"},
    {"AXON GEAR",emblem::Bodycam,"GEAR BY AXON, WHO MAKE POLICE BODY CAMERAS"},
    {"CAMERA",emblem::Camera,"A SECURITY CAMERA, OR GEAR BY ITS MAKER"},
    {"DASH CAM",emblem::Carcam,"A CAMERA IN A CAR, FILMING THE ROAD"},
    {"SPY CAMERA",emblem::Camera,"A SMALL CAMERA MADE TO BE HIDDEN"},
    {"MOTIVE",emblem::Carcam,"A TRUCK'S CAMERA, OR GEAR BY ITS MAKER"},
    {"ACTION CAM",emblem::Carcam,"A SMALL CAMERA THAT IS WORN OR MOUNTED"},
    {"CAM GLASSES",emblem::Glasses,"GLASSES THAT CAN TAKE PHOTOS AND VIDEO"},
    {"SMART GLASSES",emblem::Glasses,"SMART GLASSES. SOME HAVE A CAMERA"},
    {"AIRTAG",emblem::Tag,"APPLE'S TAG, AWAY FROM ITS OWNER"},
    {"AIRPODS",emblem::Tag,"APPLE'S EARPHONES, AWAY FROM THEIR OWNER"},
    {"APPLE DEVICE",emblem::Tag,"A PHONE, TABLET OR LAPTOP, AWAY FROM ITS OWNER"},
    {"FIND MY TAG",emblem::Tag,"A TAG THAT PASSING PHONES HELP TO LOCATE"},
    {"FIND HUB TAG",emblem::Tag,"A TAG THAT PASSING PHONES HELP TO LOCATE"},
    {"SMARTTAG",emblem::Tag,"A TAG THAT PASSING PHONES HELP TO LOCATE"},
    {"TILE",emblem::Tag,"A TAG THAT PASSING PHONES HELP TO LOCATE"},
    {"TRACKER",emblem::Tag,"A TAG THAT PASSING PHONES HELP TO LOCATE"},
    {"DRONE ID",emblem::Drone,"A DRONE SAYING WHO AND WHERE IT IS"},
    {"DRONE",emblem::Drone,"A DRONE, OR GEAR BY ITS MAKER"},
    {"DJI GEAR",emblem::Drone,"BY DJI: A DRONE, A CONTROLLER OR A CAMERA"},
    {"VEHICLE",emblem::Vehicle,"A ROUTER OF THE KIND FITTED IN FLEET CARS"},
    {"KARR ALARM",emblem::Vehicle,"A CAR ALARM THAT DEALERS FIT"},
    {"TRAIN GEAR",emblem::Vehicle,"GEAR BY A MAKER FOR TRAINS"},
    {"MEDICAL GEAR",emblem::Sensor,"GEAR BY A MAKER OF DEFIBRILLATORS"},
    {"LIGHTBAR",emblem::Vehicle,"LIGHTS OR SIREN GEAR FOR A SERVICE CAR"},
    {"RADAR",emblem::Sensor,"GEAR THAT MEASURES THE SPEED OF CARS"},
    {"RADIO",emblem::Radio,"A TWO-WAY RADIO, OR GEAR BY ITS MAKER"},
    {"RECORDER",emblem::Sensor,"A SMALL RECORDER FOR WHAT PEOPLE SAY"},
    {"FLIPPER",emblem::Radio,"A POCKET TOOL FOR TESTING RADIOS AND CARDS"},
    {"PINEAPPLE",emblem::Radio,"A TOOL FOR ATTACKING WI-FI NETWORKS"},
    {"PWNAGOTCHI",emblem::Radio,"A POCKET TOOL THAT COLLECTS WI-FI LOGINS"},
    {"DEAUTH FLOOD",emblem::Radio,"SOMETHING IS KNOCKING DEVICES OFF WI-FI"},
    {"EVIL TWIN",emblem::Radio,"AN OPEN COPY OF A LOCKED NETWORK"},
    {"SKIMMER?",emblem::Radio,"A RADIO LIKE A CARD SKIMMER'S"},
    {"MESHTASTIC",emblem::Radio,"A HOBBY RADIO THAT PASSES TEXT MESSAGES"},
    {"MESHCORE",emblem::Radio,"A HOBBY RADIO THAT PASSES TEXT MESSAGES"},
    {"WARDRIVE RIG",emblem::Radio,"SOMEONE ELSE MAPPING WI-FI NETWORKS"},
    {"BT SERIAL",emblem::Radio,"A HOBBY RADIO PART, BY ITS NAME"},
    {"BLE SERIAL",emblem::Radio,"A HOBBY RADIO PART. FOUND IN MANY THINGS"},
    {"GUNSHOT SENSOR",emblem::Sensor,"MAY BE A SENSOR THAT LISTENS FOR GUNSHOTS"},
    {"SENSOR",emblem::Sensor,"A SENSOR FITTED IN A STREET OR ON A POLE"},
    {"ADULT TOY",emblem::Heart,"A TOY FOR ADULTS THAT A PHONE CONTROLS"},
    {"MY LIST",emblem::Unknown,"SOMETHING YOU ASKED IT TO WATCH FOR"},      // OwnWatch::label.
};
// By the kind the list gives, else by the alert's own label.
inline const ThingWords& thingFor(const char* what,const char* label) {
    static constexpr ThingWords other{"",emblem::Unknown,"ON YOUR WATCH LIST"};
    for(const char* word:{what,label})if(word && *word)for(const auto& t:thingWords)if(!std::strcmp(t.word,word))return t;
    return other;
}

struct AlertCardModel {
    const char* name="";            // What it was listed as: the maker, or the kind.
    const char* what="";            // The kind when `name` is a maker.
    const char* level="";skateboard::Role levelRole=skateboard::Role::Muted;   // HIGH, MED, LOW, SEEN.
    const char* heard="";           // "4 S AGO".
    const char* signal="";          // "-61 dBm", or why there is none.
    const char* why="";             // "BY ITS MAKER'S ADDRESS".
    const char* extra="";skateboard::Role extraRole=skateboard::Role::Muted;   // The maker, or NOT RECENT.
    int bars=0;                     // 0 to 4 quarters of the ring round the emblem.
    const int8_t* trace=nullptr;std::size_t traceCount=0;const char* traceSpan="";   // dBm, oldest first; 0 unheard.
    std::array<skateboard::ControlModel,3> footer{};
    const char* named="";           // A name of its own that the header and the kind do not say: the network an evil twin wears.
};

class AlertCard final : public skateboard::Screen {
public:
    explicit AlertCard(const AlertCardModel& model):m_(model) {}
    skateboard::Control footerControl(skateboard::Size size,std::size_t i) const {
        using namespace skateboard;
        const auto& f=m_.footer[i<3?i:0];
        if(i>=3 || !f.label)return {{},nullptr,0,Availability::Hidden};
        const Chrome c=chrome(size);return {skateboard::buttonBounds(c.footer,m_.footer.data(),3,i,c.gap),f.label,f.action,f.state};
    }
    skateboard::HitList hits(skateboard::Size size) const override {
        skateboard::HitList hits;for(std::size_t i=0;i<3;++i)footerControl(size,i).addHit(hits);return hits;
    }
    void paint(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& t) const override {
        using namespace skateboard;
        if(!supported(size))return;
        const Chrome c=chrome(size);const Rect b=c.body;const bool tall=size.height>size.width;
        p.fill({0,0,size.width,size.height},t.background);
        const ThingWords& thing=thingFor(m_.what,m_.name);
        const int s=t.textScale,line=9*s;const uint16_t ink=color(t,m_.levelRole);
        const auto chip=[&](int cx,int cy){const int wide=int(std::strlen(m_.level))*6*s+12;const Rect r{cx,cy,wide,line+4};p.fill(r,ink);p.text(r,m_.level,t.background,s);};
        const int x=tall?b.x:b.x+badgeSide+14,w=tall?b.w:b.x+b.w-x;int y=b.y;
        paintBadge(p,thing.emblem,b.x+badgeSide/2,b.y+badgeSide/2-2,m_.bars,ink,t);
        if(tall) {                                          // Beside it: the level, how strong, how long ago.
            const int sx=b.x+badgeSide+14,sw=b.x+b.w-sx;
            chip(sx,b.y+8);
            p.label({sx,b.y+42,sw,9*(s+1)},m_.signal,t.bright,Align::Left,s+1);
            p.label({sx,b.y+80,sw,line},m_.heard,t.muted,Align::Left,s);
            p.label({sx,b.y+104,sw,line},m_.extra,color(t,m_.extraRole),Align::Left,s);
            y=b.y+badgeSide+6;
            if(*m_.what){p.label({x,y,w,line+2},m_.what,t.bright,Align::Left,s);y+=line+6;}       // Else the header says it.
            if(*m_.named)y=words(p,m_.named,x,y,w,t.bright,s)+4;
        } else {
            const int wide=int(std::strlen(m_.level))*6*s+12;chip(x+w-wide,y);
            p.label({x,y,w-wide-6,line+4},*m_.what?m_.what:m_.name,t.bright,Align::Left,s);y+=line+10;
            p.label({b.x,b.y+badgeSide+2,badgeSide,line},m_.signal,t.bright,Align::Center,s);
            p.label({b.x,b.y+badgeSide+2+line+2,badgeSide,line},m_.heard,color(t,m_.extraRole),Align::Center,s);
            if(*m_.named)y=words(p,m_.named,x,y,w,t.bright,s)+4;
        }
        y=words(p,thing.says,x,y,w,t.text,s);y+=4;
        p.label({x,y,w,line},m_.why,ink,Align::Left,s);
        y+=line+6;
        const int floor=c.footer.y-c.gap;
        if(floor-y>=26)trace(p,{x,y,w,floor-y},ink,t);
        for(std::size_t i=0;i<3;++i)footerControl(size,i).paint(p,t);
    }
private:
    static int words(skateboard::Painter& p,const char* text,int x,int y,int w,uint16_t ink,int s) {
        const int room=std::max(1,w/(6*s));char line[64];
        while(*text) {
            int n=0,cut=0;
            while(text[n] && n<room && n<63){if(text[n]==' ')cut=n;++n;}
            if(text[n] && text[n]!=' ' && cut)n=cut;
            std::memcpy(line,text,std::size_t(n));line[n]=0;p.label({x,y,w,8*s},line,ink,skateboard::Align::Left,s);y+=9*s;
            text+=n;while(*text==' ')++text;
        }
        return y;
    }
    // Its signal over time: one smooth line over a faint ground, the newest at the right.
    void trace(skateboard::Painter& p,skateboard::Rect r,uint16_t ink,const skateboard::Theme& t) const {
        using namespace skateboard;
        const int n=std::min(int(m_.traceCount),64),wide=std::min(r.w,480),high=(r.h-14)*16;
        const auto heard=[&](int i){return i>=0 && i<n && m_.trace[i] && m_.trace[i]>-100;};
        bool any=false;for(int i=0;i<n && !any;++i)any=heard(i);
        // Where the line is above each column, in sixteenths of a pixel; -1 where nothing was heard.
        std::array<int16_t,481> at;at.fill(-1);
        const auto height=[&](int i){return 12*16+high-std::clamp((m_.trace[i]+100)*high/65,16,high);};
        for(int x=0;any && x<=wide;++x) {
            const int pos=x*n*2-wide,mid=pos<0?-1:pos/(2*wide),part=pos-mid*2*wide;      // Between sample mid and the next, from centre to centre.
            const bool a=heard(mid),b=heard(mid+1);
            if(a && b)at[std::size_t(x)]=int16_t(height(mid)+int(int64_t(height(mid+1)-height(mid))*part/(2*wide)));
            else if(a && part<wide)at[std::size_t(x)]=int16_t(height(mid));
            else if(b && part>=wide)at[std::size_t(x)]=int16_t(height(mid+1));
        }
        const Rect show=p.kept({r.x,r.y,wide,r.h});std::array<uint16_t,480> row;
        for(int y=show.y;y<show.y+show.h;++y) {
            const int up=(y-r.y)*16;const bool rule=y==r.y+r.h-1,faint=any && !rule && (y-r.y-12)%std::max(1,(r.h-13)/3)==0 && y>r.y+8;
            const uint16_t paper=rule?t.border:t.background,ground=rule?t.border:blend(t.background,ink,12+(r.y+r.h-y)*58/std::max(1,r.h)),dots=blend(t.background,t.border,130);
            for(int x=0;x<wide;++x) {
                const int a=at[std::size_t(x)],b=at[std::size_t(x+1)]<0?a:at[std::size_t(x+1)];uint16_t k=faint && x%6<2?dots:paper;
                if(a>=0 && !rule) {
                    const int top=std::min(a,b)-18,foot=std::max(a,b)+18,in=std::min(up+16,foot)-std::max(up,top);
                    if(up>=foot-16)k=ground;
                    if(in>0)k=blend(k,ink,std::min(16,in)*16);
                }
                row[std::size_t(x)]=k;
            }
            p.pixels(r.x,y,row.data(),wide);
        }
        p.label({r.x,r.y,r.w,8},any?m_.traceSpan:"NO SIGNAL KEPT YET",t.muted,Align::Left,1);
    }
    const AlertCardModel& m_;
};
}
