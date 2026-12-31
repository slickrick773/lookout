#pragma once
// Plate readers, and police and city cameras, as mapped, for a board whose card another task has (map_picture.h is the same for the map's
// squares): the page's loop says which part of the map it shows and draws from what is there; the card's task
// reads the list (CameraCache, manager_cameras.h) and hands over a part whole. Neither waits for the other.
//
// Two rooms. One is the loop's, the marks now drawn; the other is the card's task's to fill, until it says it is
// ready, and the loop's from then until it has taken it, when the two change places. Until a part has come the
// marks of the last one stay, where they are on the map. Guard holds the question alone: a copy of some 170 bytes.
#include "manager_cameras.h"
#include <atomic>
namespace lookout::manager {
template<class Guard,class Reader> class CameraRelay final : public MappedCameras {
public:
    static constexpr uint32_t patienceMs=2000;             // Longer without the part asked for, and the page says that some are not shown.
    // `memory` is room for twice `count` cameras; `block` for 512 bytes.
    // `zoom`: by which squares a part is asked for and kept, the index's own or finer ones (CameraCache).
    CameraRelay(Reader& reader,MappedCamera* memory,std::size_t count,uint8_t* block,uint8_t zoom=cameras::zoom):
        memory_(memory),room_(count),down_(32u-zoom),cache_(reader,memory+count,count,block,zoom) {}

    // ---- The page's loop.
    // The list on the card in now, or a header with nothing in it. Nothing of the last one is kept, nor what is being read of it.
    void card(const cameras::Header& header) {
        header_=header;++epoch_;held_=lacking_=refused_=overdue_=false;asked_={};
        Hold hold(guard_);
        ask_={false,epoch_,{},header};
    }
    const char* date() const override {return header_.date;}
    bool any() const override {return header_.any;}
    bool whole() const override {return lacking_?!refused_ && !overdue_:batch_[front_].whole;}
    bool crowded() const override {return held_ && !lacking_ && batch_[front_].counts.leftOut;}
    bool othersWhole() const override {return lacking_?!refused_ && !overdue_:batch_[front_].othersWhole;}
    void others(bool wanted) override {others_=wanted;}
    void kinds(bool readers,bool spots) override {plates_=readers;spots_=spots;}
    uint32_t police() const override {return header_.police;}
    uint32_t unconfirmed() const override {return header_.unconfirmed;}
    bool due(uint32_t nowMs) override {
        now_=nowMs;
        const bool news=take();
        if(!lacking_ || overdue_ || refused_ || now_-lackedAt_<patienceMs)return news;
        return overdue_=true;
    }
    const MappedCamera* under(squares::Share northWest,squares::Share southEast,std::size_t& count) override {
        count=0;
        take();
        if(!header_.any || southEast.x<northWest.x || southEast.y<northWest.y)return nullptr;
        const Part want{true,northWest.x>>down_,northWest.y>>down_,southEast.x>>down_,southEast.y>>down_,others_ && (spots_?header_.others():header_.police),plates_,spots_};
        // One cut short, for want of room, is good for its own part alone: a smaller one in it may have lost the most.
        const Batch& front=batch_[front_];
        const bool lacks=!held_ || !(front.part==want || (front.whole && front.othersWhole && front.part.covers(want)));
        if(lacks && !lacking_)lackedAt_=now_;
        if(!lacks)overdue_=false;
        lacking_=lacks;
        // With nothing lacking the question is what is there: an older one, answered late, would take it away.
        const Part need=lacks?want:front.part;
        if(!(asked_==need)) {
            asked_=need;
            Hold hold(guard_);
            ask_.any=true;ask_.part=need;
        }
        if(!held_)return nullptr;
        count=batch_[front_].count;
        return at(front_);
    }
    // What the last part handed over was, for a line of counts.
    struct Counts {std::size_t kept=0,squares=0;uint32_t leftOut=0,reads=0,failures=0,spoiled=0,othersLeftOut=0;};
    const Counts& counts() const {return counts_;}

    // ---- The card's task.
    // The part asked for, if it is not there yet. True if the card was asked for anything. Call it only while the
    // card whose list the loop was told of is mounted.
    bool serve(uint32_t nowMs) {
        if(ready_.load(std::memory_order_acquire))return false;
        Ask a;
        {Hold hold(guard_);a=ask_;}
        if(!a.any)return false;
        if(a.epoch!=seen_){seen_=a.epoch;cache_.card(a.header);served_=false;}
        const bool again=cache_.due(nowMs);                // With the part there, it is its other kinds that were refused.
        if(served_ && a.part==done_ && !(again && a.part.others))return false;
        Batch& b=batch_[1-front_];const uint32_t refusals=cache_.failures();std::size_t count=0;
        cache_.into(at(1-front_));cache_.others(a.part.others);cache_.kinds(a.part.plates,a.part.spots);
        const bool good=cache_.under({a.part.west<<down_,a.part.north<<down_},{a.part.east<<down_,a.part.south<<down_},count)!=nullptr;
        if(!good && cache_.failures()==refusals)return false;   // Refused not long ago: not asked.
        b={a.part,a.epoch,count,good && cache_.whole(),good && cache_.othersWhole(),!good,{count,cache_.squaresKept(),cache_.leftOut(),cache_.reads(),cache_.failures(),cache_.spoiled(),cache_.othersLeftOut()}};
        served_=good;done_=a.part;
        ready_.store(true,std::memory_order_release);
        return true;
    }
private:
    struct Part {                                          // From one square to another, both in it.
        bool any=false;uint32_t west=0,north=0,east=0,south=0;bool others=false,plates=true,spots=true;   // Others: the police and city cameras too, and with `spots` the spots not confirmed.
        bool operator==(const Part& o) const {return any==o.any && west==o.west && north==o.north && east==o.east && south==o.south && others==o.others && plates==o.plates && spots==o.spots;}
        bool covers(const Part& o) const {return west<=o.west && north<=o.north && east>=o.east && south>=o.south && others>=o.others && plates>=o.plates && spots>=o.spots;}
    };
    struct Ask {bool any=false;uint32_t epoch=0;Part part{};cameras::Header header{};};
    struct Batch {Part part{};uint32_t epoch=0;std::size_t count=0;bool whole=false,othersWhole=false,refused=false;Counts counts{};};
    struct Hold {
        explicit Hold(Guard& g):guard(g) {guard.enter();}
        ~Hold() {guard.leave();}
        Hold(const Hold&)=delete;Hold& operator=(const Hold&)=delete;
        Guard& guard;
    };
    MappedCamera* at(int i) const {return memory_+static_cast<std::size_t>(i)*room_;}
    // What the card's task has handed over. True if it is anything new to the page.
    bool take() {
        if(!ready_.load(std::memory_order_acquire))return false;
        const Batch& b=batch_[1-front_];bool news=false;
        if(b.epoch==epoch_) {
            counts_=b.counts;news=!b.refused || !refused_;refused_=b.refused;
            if(!b.refused){front_=1-front_;held_=true;}
        }
        ready_.store(false,std::memory_order_release);     // The other room is the card's task's again.
        return news;
    }
    Guard guard_;MappedCamera* memory_;std::size_t room_;unsigned down_;
    Ask ask_{};                                            // Held by the guard.
    Batch batch_[2]{};int front_=0;                        // The loop's; the other of the two the card's task's while ready_ is not set. front_ changes only while it is.
    std::atomic<bool> ready_{false};
    // The page's loop's own.
    cameras::Header header_{};uint32_t epoch_=0,now_=0,lackedAt_=0;Part asked_{};Counts counts_{};bool held_=false,lacking_=false,refused_=false,overdue_=false,others_=true,plates_=true,spots_=true;
    // The card's task's own.
    CameraCache<Reader> cache_;uint32_t seen_=0;Part done_{};bool served_=false;
};
}
