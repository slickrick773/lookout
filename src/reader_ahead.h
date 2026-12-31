#pragma once
// Whether the board is about to pass a mapped plate reader, or a camera the police or a city runs: from where the GPS says it is, how
// fast and which way it goes, and the list a map on the card has (MappedCameras, manager_map.h). Mapped, never heard; and with nothing
// told, one may be there. A spot nobody has confirmed is never told.
//
// Once a second while the board goes. Ten seconds of the way are looked at, 50 m at the least and 400 m at the most, and no
// further to the side than a wide street, a little more further off: a reader on the next street over is not told of. Within
// 30 m on any side is here. Which way a reader looks plays no part: many are mapped without it, or with one of two.
//
// Each once. A told place is quiet until four hours after the board was last near it, and so is any reader within 100 m of
// it: a pole at each side of a crossing is one. The way back is quiet; the next day's is told.
//
// A plate reader goes first. A city camera is told only when no reader is, not on a reader's own pole, not within 100 m of one told, and
// not in the four seconds a reader's bar is up; and one told never keeps a reader quiet, nor its notes.
#include "manager_map.h"
#include "way_heading.h"
#include <cmath>
#include <cstdint>
namespace lookout {
class ReaderAhead {
public:
    enum Telling : uint8_t {Nothing,Ahead,Here};
    struct Fix {bool good=false;double north=0,east=0;uint32_t ageMs=0;bool speedSaid=false;double mps=0;bool courseSaid=false;double degrees=0;};
    struct Told {uint32_t x=0,y=0,nearAt=0;bool city=false;};   // A place, when the board was last near it, and which kind was told there.
    struct Wanted {bool readers=false,cities=false;};      // What SETTINGS has on.
    static constexpr std::size_t most=512;
    static constexpr uint32_t everyMs=1000,freshMs=3000,quietMs=4u*3600u*1000u,toneEveryMs=60000,readerAloneMs=4000;   // The last: a reader's bar has its time (MappedBar::showsMs).
    static constexpr double seconds=10,leastM=50,mostM=400,hereM=30,sideM=30,sideShare=0.08,togetherM=100,nearM=400,poleM=30;   // The last: a city camera so near a reader still to be told is that one's.
    // So far each way the list is asked for: the 400 m looked at, and as much again that the board drives while the card is late. One
    // read refused is asked again after five seconds: 250 m at 110 mph. By squares of `askZoom`, four of them at most below 49
    // degrees from the equator, so that across a corner of the list's own large squares room for four of those is not needed.
    static constexpr double boxM=800;
    static constexpr uint8_t askZoom=14;
    // `fresh`: so long a place is good for, carried on by its speed and course. Longer where it comes by radio and much is missed.
    explicit ReaderAhead(Told (&room)[most],uint32_t fresh=freshMs):told_(room),fresh_(fresh) {}
    // `now` in milliseconds. What to say, which is nothing nearly always; `list` is asked for the part round the board.
    Telling step(uint32_t now,const Fix& fix,manager::MappedCameras& list,Wanted wanted) {
        namespace squares=manager::squares;
        if(looked_ && now-lookedAt_<everyMs)return Nothing;
        looked_=true;lookedAt_=now;
        for(std::size_t i=0;i<count_;)if(now-told_[i].nearAt>=quietMs)told_[i]=told_[--count_];else ++i;
        if(!fix.good || fix.ageMs>=fresh_ || !list.any() || std::fabs(fix.north)>80 || !(wanted.readers || wanted.cities))return Nothing;
        const double cosine=std::cos(fix.north*squares::pi/180),share=40075016.7*cosine/4294967296.0;    // Metres in one share of the map, either way.
        const bool goes=fix.speedSaid && fix.mps>=WayHeading::goesMps && fix.courseSaid && fix.degrees>=0 && fix.degrees<360;
        const double way=fix.degrees*squares::pi/180;
        const float toEast=goes?static_cast<float>(std::sin(way)):0,toNorth=goes?static_cast<float>(std::cos(way)):0;
        auto here=squares::share(fix.north,fix.east);
        if(goes) {                                         // Where it is by now.
            const double on=fix.mps*fix.ageMs/1000/share;
            here.x+=static_cast<uint32_t>(static_cast<int32_t>(on*toEast));here.y-=static_cast<uint32_t>(static_cast<int32_t>(on*toNorth));
        }
        const float metres=static_cast<float>(share);
        const int32_t near=static_cast<int32_t>(nearM/share),together=static_cast<int32_t>(togetherM/share);
        for(std::size_t i=0;i<count_;++i)if(within(told_[i].x,told_[i].y,here.x,here.y,near))told_[i].nearAt=now;     // Parked by one too: it does not tell again as the board drives off.
        const std::size_t many=ask(now,here,static_cast<uint32_t>(boxM/share),list,wanted);
        if(!goes || !have_)return Nothing;
        const float reach=static_cast<float>(std::min(mostM,std::max(leastM,fix.mps*seconds)));
        const int32_t far=static_cast<int32_t>((mostM+poleM)/share)+1;
        // Whether one stands on the way, no further along it than `upTo`; how far off it is, and whether it is here.
        const auto onTheWay=[&](const manager::MappedCamera& c,float upTo,float& off,bool& at) {
            if(!within(c.at.x,c.at.y,here.x,here.y,far))return false;
            const float east=static_cast<int32_t>(c.at.x-here.x)*metres,north=-(static_cast<int32_t>(c.at.y-here.y)*metres);
            const float along=east*toEast+north*toNorth,side=std::fabs(east*toNorth-north*toEast);
            off=std::sqrt(east*east+north*north);at=off<=static_cast<float>(hereM);
            return at || (along>0 && along<=upTo && side<=static_cast<float>(sideM)+static_cast<float>(sideShare)*along);
        };
        // A reader is quiet for a reader told near it; a city camera for either kind.
        const auto quiet=[&](const manager::MappedCamera& c,bool city) {
            for(std::size_t t=0;t<count_;++t)
                if((city || !told_[t].city) && within(told_[t].x,told_[t].y,c.at.x,c.at.y,together) && apart(told_[t],c.at,metres)<=static_cast<float>(togetherM))return true;
            return false;
        };
        // On the pole of a reader that is about to be told, a step further on at the most.
        const auto readersOwn=[&](const manager::MappedCamera& c) {
            for(std::size_t i=0;wanted.readers && i<many;++i) {
                float off=0;bool at=false;const auto& r=have_[i];
                if(r.kind==manager::MappedCamera::PlateReader && apart({r.at.x,r.at.y,0,false},c.at,metres)<=static_cast<float>(poleM) &&
                   onTheWay(r,reach+static_cast<float>(poleM),off,at) && !quiet(r,false))return true;
            }
            return false;
        };
        std::size_t which=many;bool isHere=false;
        const auto nearest=[&](bool city) {
            float best=0;
            for(std::size_t i=0;i<many;++i) {
                const auto& c=have_[i];float off=0;bool at=false;
                if(c.kind!=(city?manager::MappedCamera::Police:manager::MappedCamera::PlateReader) || !onTheWay(c,reach,off,at) || (which<many && off>=best) || quiet(c,city) || (city && readersOwn(c)))continue;
                best=off;which=i;isHere=at;
            }
            return which<many;
        };
        const bool reader=wanted.readers && nearest(false);
        if(!reader && !(wanted.cities && (!readerTold_ || now-readerToldAt_>=readerAloneMs) && nearest(true)))return Nothing;
        city_=!reader;remember(have_[which].at,now,city_);++tellings_;cities_+=city_;
        if(reader){readerTold_=true;readerToldAt_=now;}
        // A reader's notes wait for a reader's alone; a city camera's one for whatever sounded last.
        const auto past=[&](bool sounded,uint32_t at) {return !sounded || now-at>=toneEveryMs;};
        toneDue_=past(toned_,tonedAt_) && (reader || past(cityToned_,cityTonedAt_));
        if(toneDue_){(reader?toned_:cityToned_)=true;(reader?tonedAt_:cityTonedAt_)=now;}
        return isHere?Here:Ahead;
    }
    bool city() const {return city_;}                      // Of the last telling: a camera the police or a city runs, and no plate reader.
    bool toneDue() const {return toneDue_;}                // Of the last telling: a tone at most once a minute, however many are passed; but a reader's is due though a city camera had one just before.
    // Counts alone, for a line of them.
    uint32_t tellings() const {return tellings_;}
    uint32_t cities() const {return cities_;}              // Of those, the city cameras.
    std::size_t quiet() const {return count_;}
    bool narrow() const {return narrow_;}                  // The board's own square of askZoom alone is asked for: there was no room for all round it.
private:
    static bool within(uint32_t ax,uint32_t ay,uint32_t bx,uint32_t by,int32_t shares) {
        const int32_t x=static_cast<int32_t>(ax-bx),y=static_cast<int32_t>(ay-by);
        return x>=-shares && x<=shares && y>=-shares && y<=shares;
    }
    static float apart(const Told& a,manager::squares::Share b,float metres) {
        const float x=static_cast<int32_t>(a.x-b.x)*metres,y=static_cast<int32_t>(a.y-b.y)*metres;
        return std::sqrt(x*x+y*y);
    }
    // The readers round the board, and the city cameras if they are wanted, which have what room the readers leave (CameraCache); where
    // there is no room for all of the readers, the ones of its own square alone, until it is in another. A
    // card that is late or refuses is no want of room: all round is still asked for, and what came last is gone by until it is there.
    std::size_t ask(uint32_t now,manager::squares::Share here,uint32_t box,manager::MappedCameras& list,Wanted wanted) {
        constexpr unsigned down=32-askZoom;
        const uint32_t square=(here.y>>down)<<askZoom|here.x>>down;
        if(square!=square_){square_=square;narrow_=false;}
        list.others(wanted.cities);list.kinds(wanted.readers,false);list.due(now);
        std::size_t count=0;
        const auto under=[&] {
            const auto less=[&](uint32_t v) {return v>box?v-box:0;};const auto more=[&](uint32_t v) {return v<UINT32_MAX-box?v+box:UINT32_MAX;};
            have_=narrow_?list.under(here,here,count):list.under({less(here.x),less(here.y)},{more(here.x),more(here.y)},count);
        };
        under();
        if(!narrow_ && list.crowded()){narrow_=true;under();}
        return have_?count:0;
    }
    void remember(manager::squares::Share at,uint32_t now,bool city) {
        std::size_t to=count_;
        if(count_<most)++count_;
        else {to=0;for(std::size_t i=1;i<most;++i)if(now-told_[i].nearAt>now-told_[to].nearAt)to=i;}    // The one longest gone makes room.
        told_[to]={at.x,at.y,now,city};
    }
    Told* told_;uint32_t fresh_;std::size_t count_=0;const manager::MappedCamera* have_=nullptr;
    uint32_t lookedAt_=0,tonedAt_=0,cityTonedAt_=0,readerToldAt_=0,tellings_=0,cities_=0,square_=UINT32_MAX;
    bool looked_=false,toned_=false,cityToned_=false,readerTold_=false,toneDue_=false,city_=false,narrow_=false;
};
}
