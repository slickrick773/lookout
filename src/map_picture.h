#pragma once
// The map under the way on a board with no room for unpacked squares (manager_map.h keeps those): one picture a
// little larger than the room, filled a piece at a time by whoever reads the card and drawn from by the page.
//
// The picture is cells of 32 by 32 pixels, plain RGB565, `across` by `down` of them. It wraps round both ways: a
// cell of the whole map always lies at its column over `across` and its row over `down`, what is left, so a step
// east lets go of one column and writes the next in its place, and nothing is moved. The page says which part of
// the whole map it shows (want()); the cells wanted are those, and as many more about them as the picture has,
// most of them on the side the way is going to. Each has a tag: which cell of the map it holds whole, or none.
//
// Two tasks. The page's loop calls card(), want(), came(), draw() and the rest of Squares. The card's task calls
// next(), put(), again() and done(), and is the only one that writes pixels. Neither waits for the other.
//   - Guard holds the tags, what is wanted, and the squares known not to be there. It is held for a copy or for a
//     look at a few cells, never over a read, an unpacking or a drawing: a critical section will do.
//   - The pixels have no guard, but a rule. Under the guard, the card's task takes a cell only if its tag is not
//     what is wanted there now, and clears the tag; it sets the tag, under the guard, once the whole square has
//     come and its checksum is right. The page draws only cells whose tag is what it wants, and only the page
//     changes what is wanted: so a cell being drawn is never written, and one being written is never drawn.
//   - What is wanted may change in the middle of a square. Cells no longer wanted are let go at the next piece;
//     when none is left, put() says so and the rest of the square need not be read.
// The packs go with the squares. card() is told of a Packs that nobody writes to from then on, and a square to read
// comes with the one it is to be read by: so the card's task never reads by another card's list. It reads a card's
// manifests, between two squares, into a second Packs, and hands that over; once the page has called card() with
// it the first is free for the next card.
#include "manager_packs.h"
#include <atomic>
namespace lookout::manager {
namespace picture {
constexpr int cell=32,inSquare=squares::side/cell;     // Pixels to a cell's side; cells to a square's.
constexpr std::size_t most=192,bytes=most*cell*cell*2; // Cells, and their room: 17 by 11, or 12 by 16, for a screen of 480 by 320 either way up.
// How the reading of a square ended. Missing: no pack has it. Bad: what is there is no square. Card: the card
// could not be read. Dropped: nobody wants it any more.
enum class Got : uint8_t {Good,Missing,Bad,Card,Dropped};
struct Job {uint8_t zoom=0;uint32_t column=0,row=0;const Packs* packs=nullptr;};   // A square to read, and by which packs.
}

// Guard has `void enter()` and `void leave()`. The object itself is about 6 KB and may be in external memory; a
// guard that may not be is kept elsewhere and named by a Guard that points to it.
template<class Guard> class MapPicture final : public Squares {
public:
    using Got=picture::Got;using Job=picture::Job;
    static constexpr int cell=picture::cell,inSquare=picture::inSquare;
    static constexpr std::size_t missesKept=48;
    static constexpr uint32_t againMs=250;             // While cells come, the page is drawn again no oftener than this.
    static constexpr int behind=12,turned=6;           // Pixels kept behind the way as it goes, and how far back it must come to be going back.
    static constexpr uint8_t tries=3;                  // A square the card failed on so many times running is let be.
    // `memory` is room for `cells` cells of 2,048 bytes: picture::bytes for picture::most of them.
    MapPicture(uint16_t* memory,std::size_t cells):memory_(memory),cells_(std::min(cells,picture::most)) {}

    // ---- The page's loop.
    // Another card's squares, or none: nothing kept of the last, and what is being read of it now comes to nothing.
    // Said after every mount, the same card's too: squares it failed on are asked for again.
    void card(uint32_t zooms,const char* credit,const Packs* packs) {
        zooms_=zooms;std::snprintf(credit_,sizeof credit_,"%s",credit?credit:"");
        Hold hold(guard_);
        packs_=packs;
        tags_.fill(0);missCount_=missNext_=0;fails_=0;++epoch_;++version_;++arrived_;
    }
    uint32_t zooms() const override {return zooms_;}
    const char* credit() const override {return credit_;}
    uint32_t zoomsAt(squares::Share at) const override {return packs_?packs_->zoomsAt(at)&zooms_:zooms_;}
    const char* creditAt(squares::Share at) const override {return packs_?packs_->creditAt(at):credit_;}
    void view() override {}
    const uint16_t* square(uint8_t,uint32_t,uint32_t) override {return nullptr;}   // It has none whole: it draws itself.
    bool draws() const override {return true;}
    bool want(uint8_t zoom,int64_t left,int64_t top,int wide,int high) override {
        if(!memory_ || !cells_ || zoom>squares::deepest || wide<=0 || high<=0)return false;
        Window w=window_;
        shape(wide,high,w.x.count,w.y.count);
        const bool shaped=w.x.count!=window_.x.count || w.y.count!=window_.y.count,fresh=shaped || !w.any || zoom!=w.zoom;
        w.any=true;w.zoom=zoom;
        w.x.move(left,wide,fresh);w.y.move(top,high,fresh);
        {
            Hold hold(guard_);
            if(shaped){tags_.fill(0);++epoch_;}            // Every cell lies elsewhere now.
            if(fresh || !w.same(window_))++version_;
            window_=w;drawn_=looked_=arrived_;             // The page draws after this, so what has come by now is in that.
        }
        return look().any;
    }
    // True when the page is to be drawn again: cells in the room have come, or are known not to be there.
    bool came(uint32_t nowMs) override {
        uint32_t now;
        {Hold hold(guard_);now=arrived_;}
        if(now==drawn_)return false;
        if(nowMs-cameAt_<againMs) {                        // Soon again only if that was the last of them.
            if(now==looked_)return false;
            looked_=now;
            if(!look().whole)return false;
        }
        cameAt_=nowMs;drawn_=now;
        return true;
    }
    bool more() const override {Hold hold(guard_);return arrived_!=drawn_;}
    // The cells that are there, in the part of the room the painter shows. The rest is left as it is.
    void draw(skateboard::Painter& p,skateboard::Rect room,skateboard::Rect strip,uint8_t zoom,int64_t left,int64_t top) const override {
        const Window& w=window_;                           // Only this loop changes it.
        strip=skateboard::intersect(strip,room);
        if(!w.any || zoom!=w.zoom || strip.w<=0 || strip.h<=0)return;
        const int64_t x0=left+(strip.x-room.x),y0=top+(strip.y-room.y),x1=x0+strip.w,y1=y0+strip.h;
        const int32_t c0=std::max(over(x0),w.x.first),c1=std::min(over(x1-1),w.x.first+w.x.count-1);
        const int32_t r0=std::max(over(y0),w.y.first),r1=std::min(over(y1-1),w.y.first+w.y.count-1);
        for(int32_t r=r0;r<=r1;++r) {
            bool have[picture::most];
            {
                Hold hold(guard_);
                for(int32_t c=c0;c<=c1;++c)have[c-c0]=tags_[w.at(c,r)]==key(zoom,c,r);
            }
            const int64_t cellTop=int64_t{r}*cell;
            const uint16_t* rows=memory_+static_cast<std::size_t>(w.y.slot(r))*cell*w.stride();
            for(int64_t y=std::max(y0,cellTop);y<std::min(y1,cellTop+cell);++y)for(int32_t c=c0;c<=c1;) {
                if(!have[c-c0]){++c;continue;}
                // Cells side by side in the picture go as one row: up to the first that is not there, or where it wraps.
                int32_t end=c+1;
                while(end<=c1 && have[end-c0] && w.x.slot(end))++end;
                const int64_t from=std::max(x0,int64_t{c}*cell),to=std::min(x1,int64_t{end}*cell);
                p.pixels(room.x+static_cast<int>(from-left),room.y+static_cast<int>(y-top),
                         rows+static_cast<std::size_t>(y-cellTop)*w.stride()+w.x.slot(c)*cell+(from-int64_t{c}*cell),static_cast<int>(to-from));
                c=end;
            }
        }
    }
    // Every cell in the room is there, or known not to be.
    bool whole() {return look().whole;}
    // How it stands, for a line of counts: the map's cells wanted, those that are there, those known to have no
    // picture, and those in the room still to come.
    struct Cells {int wanted=0,there=0,plain=0,late=0;};
    Cells cells() {
        {Hold hold(guard_);seenTags_=tags_;}
        const Window& w=window_;Cells n;
        if(!w.any)return n;
        for(int32_t r=w.y.first;r<w.y.first+w.y.count;++r)for(int32_t c=w.x.first;c<w.x.first+w.x.count;++c) {
            if(!onMap(w.zoom,c,r))continue;
            const uint64_t tag=seenTags_[w.at(c,r)],is=key(w.zoom,c,r);
            ++n.wanted;n.there+=tag==is;n.plain+=tag==(is|blank);n.late+=(tag&~blank)!=is && w.shows(c,r);
        }
        return n;
    }

    // ---- The card's task.
    // The next square with cells missing: those in the room first, the nearest its middle first, then those about
    // it. False if none is. After a true one come put()s and one done().
    bool next(Job& job) {
        for(busy_=false;;) {
            Window w;uint32_t epoch;
            {Hold hold(guard_);w=window_;epoch=epoch_;scan_=tags_;}
            if(!w.any)return false;
            int64_t best=INT64_MAX;int32_t column=0,row=0;
            for(int32_t r=w.y.first;r<w.y.first+w.y.count;++r)for(int32_t c=w.x.first;c<w.x.first+w.x.count;++c) {
                if(!onMap(w.zoom,c,r) || (scan_[w.at(c,r)]&~blank)==key(w.zoom,c,r))continue;
                const int64_t x=2*int64_t{c}-w.x.shown-w.x.last,y=2*int64_t{r}-w.y.shown-w.y.last;
                const int64_t far=x*x+y*y+(w.shows(c,r)?0:int64_t{1}<<32);
                if(far<best){best=far;column=c;row=r;}
            }
            if(best==INT64_MAX)return false;
            const Job found{w.zoom,static_cast<uint32_t>(column/inSquare),static_cast<uint32_t>(row/inSquare)};
            Hold hold(guard_);
            if(epoch!=epoch_)continue;
            if(missed(found)){plain(found);continue;}      // Known not to be there: its cells are done with, and nothing is read.
            job_=found;job_.packs=packs_;job=job_;jobEpoch_=epoch;jobStride_=w.stride();seen_=version_-1;busy_=true;begin();
            return true;
        }
    }
    // The square's next bytes, any number of them, as its rows run. False: no more of it is wanted, so stop and say Dropped.
    bool put(const uint8_t* bytes,std::size_t count) {
        if(!busy_)return false;
        if(count>squares::bytes-at_){tooLong_=true;return false;}
        {Hold hold(guard_);if(!still())return false;}
        while(count) {
            if(at_%rowOfCells==0){Hold hold(guard_);take(static_cast<int>(at_/rowOfCells));}
            const std::size_t line=at_/lineBytes,x=at_%lineBytes,some=std::min(count,cellLine-x%cellLine);
            const int into=taken_[line/cell*inSquare+x/cellLine];
            if(into>=0) {
                const int across=jobStride_/cell;
                uint16_t* to=memory_+(static_cast<std::size_t>(into/across)*cell+line%cell)*jobStride_+into%across*cell;
                std::memcpy(reinterpret_cast<uint8_t*>(to)+x%cellLine,bytes,some);
            }
            at_+=some;bytes+=some;count-=some;
        }
        return true;
    }
    // The same square from its start, out of another pack: what came of it is not to be kept.
    void again() {if(busy_)begin();}
    // How it ended. Its cells are the page's to draw only now, and only if it is Good and all of it came.
    void done(Got got) {
        if(!busy_)return;
        busy_=false;
        if(tooLong_ || (got==Got::Good && at_!=squares::bytes))got=Got::Bad;
        counts_[static_cast<std::size_t>(got)].fetch_add(1,std::memory_order_relaxed);
        Hold hold(guard_);
        if(epoch_!=jobEpoch_)return;                       // Another card's, or the picture has another shape.
        if(got==Got::Good) {
            fails_=0;
            for(int i=0;i<inSquare*inSquare;++i)if(taken_[i]>=0) {
                const int32_t c=column(i),r=row(i);
                if(!window_.wants(job_.zoom,c,r))continue;
                tags_[taken_[i]]=key(job_.zoom,c,r);
                if(window_.shows(c,r))++arrived_;
            }
        } else if(got==Got::Card) {
            fails_=same(failed_,job_)?static_cast<uint8_t>(fails_+1):uint8_t{1};failed_=job_;
            if(fails_>=tries){fails_=0;miss();}
        } else if(got!=Got::Dropped)miss();
    }
    // How many squares ended so, since the start. Either task may ask.
    uint32_t count(Got got) const {return counts_[static_cast<std::size_t>(got)].load(std::memory_order_relaxed);}
private:
    static constexpr uint64_t blank=uint64_t{1}<<63;       // On a tag: that cell of the map is known to have no picture.
    static constexpr std::size_t lineBytes=squares::side*2,cellLine=cell*2,rowOfCells=lineBytes*cell;
    struct Hold {
        explicit Hold(Guard& g):guard(g) {guard.enter();}
        ~Hold() {guard.leave();}
        Hold(const Hold&)=delete;Hold& operator=(const Hold&)=delete;
        Guard& guard;
    };
    static int32_t over(int64_t pixel) {return static_cast<int32_t>(pixel>=0?pixel/cell:-((-pixel+cell-1)/cell));}
    static bool onMap(uint8_t zoom,int32_t c,int32_t r) {const int32_t n=static_cast<int32_t>(squares::across(zoom))*inSquare;return c>=0 && r>=0 && c<n && r<n;}
    static uint64_t key(uint8_t zoom,int32_t c,int32_t r) {return (uint64_t{zoom}<<42|uint64_t(uint32_t(c)&0x1FFFFF)<<21|(uint32_t(r)&0x1FFFFF))+1;}   // Never 0: that is none.
    // One way of the picture: how many cells it has, the first of the map's in it, and those the room shows.
    struct Span {
        int count=0;int32_t first=0,shown=0,last=0;int64_t furthest=0;int going=0;
        int slot(int32_t c) const {const int m=static_cast<int>(c%count);return m<0?m+count:m;}
        bool has(int32_t c) const {return c>=first && c<first+count;}
        bool shows(int32_t c) const {return c>=shown && c<=last;}
        // The room now begins at pixel `from` of the map. The cells there are over are kept ahead of it, all but `behind`
        // pixels, and are moved only when they must be: a place that wanders by a few pixels moves nothing.
        void move(int64_t from,int size,bool fresh) {
            shown=over(from);last=over(from+size-1);
            if(last-shown>=count){shown+=(last-shown+1-count)/2;last=shown+count-1;}   // A room larger than the picture has its middle.
            const int64_t spare=int64_t{count}*cell-size;
            if(fresh || last<first || shown>=first+count){first=over(from-spare/2+cell/2);going=0;furthest=from;}
            else {
                if(!going){if(from!=furthest){going=from>furthest?1:-1;furthest=from;}}
                else if((from-furthest)*going>0)furthest=from;
                else if((furthest-from)*going>=turned){going=-going;furthest=from;}
                const int64_t ahead=std::max<int64_t>(0,spare-cell-behind),left=from-int64_t{first}*cell,right=spare-left;
                if(going>0 && right<ahead)first+=static_cast<int32_t>((ahead-right+cell-1)/cell);
                if(going<0 && left<ahead)first-=static_cast<int32_t>((ahead-left+cell-1)/cell);
            }
            if(shown<first)first=shown;
            if(last>=first+count)first=last-count+1;
        }
    };
    struct Window {
        bool any=false;uint8_t zoom=0;Span x,y;
        int stride() const {return x.count*cell;}
        int at(int32_t c,int32_t r) const {return y.slot(r)*x.count+x.slot(c);}
        bool shows(int32_t c,int32_t r) const {return x.shows(c) && y.shows(r);}
        bool wants(uint8_t z,int32_t c,int32_t r) const {return any && z==zoom && x.has(c) && y.has(r);}
        bool same(const Window& o) const {return x.first==o.x.first && y.first==o.y.first;}
    };
    // Cells each way for a room: as many as it can ever lie over, then one more at a time where there is least to spare.
    void shape(int wide,int high,int& across,int& down) const {
        const auto needs=[](int size) {return (size+2*(cell-1))/cell;};
        const int room=static_cast<int>(cells_);
        across=std::min(needs(wide),room);down=std::min(needs(high),room);
        while(across*down>room){if(across>=down)--across;else --down;}
        for(;;) {
            const bool more=(across+1)*down<=room,higher=across*(down+1)<=room;
            if(!more && !higher)return;
            if(more && (!higher || across*cell-wide<=down*cell-high))++across;else ++down;
        }
    }
    struct Look {bool whole,any;};                         // The room's cells: none still to come; one that is there, or may be.
    Look look() {
        {Hold hold(guard_);seenTags_=tags_;}
        const Window& w=window_;Look l{true,false};
        if(!w.any)return l;
        for(int32_t r=w.y.shown;r<=w.y.last;++r)for(int32_t c=w.x.shown;c<=w.x.last;++c) {
            if(!onMap(w.zoom,c,r))continue;
            const uint64_t tag=seenTags_[w.at(c,r)],is=key(w.zoom,c,r);
            if(tag!=(is|blank))l.any=true;
            if((tag&~blank)!=is)l.whole=false;
        }
        return l;
    }
    int32_t column(int i) const {return static_cast<int32_t>(job_.column)*inSquare+i%inSquare;}
    int32_t row(int i) const {return static_cast<int32_t>(job_.row)*inSquare+i/inSquare;}
    static bool same(const Job& a,const Job& b) {return a.zoom==b.zoom && a.column==b.column && a.row==b.row;}
    void begin() {at_=0;tooLong_=false;taken_.fill(-1);}
    // ---- These with the guard held.
    bool missing(int i) const {                            // This cell of the square is wanted and is not there.
        const int32_t c=column(i),r=row(i);
        return window_.wants(job_.zoom,c,r) && (tags_[window_.at(c,r)]&~blank)!=key(job_.zoom,c,r);
    }
    // Whether anything of the square is still wanted, those taken that are not let go.
    bool still() {
        if(epoch_!=jobEpoch_)return false;
        if(seen_==version_)return true;
        seen_=version_;
        bool any=false;
        const int begun=static_cast<int>((at_+rowOfCells-1)/rowOfCells)*inSquare;
        for(int i=0;i<inSquare*inSquare;++i) {
            if(taken_[i]>=0 && !window_.wants(job_.zoom,column(i),row(i)))taken_[i]=-1;
            any=any || taken_[i]>=0 || (i>=begun && missing(i));
        }
        return any;
    }
    void take(int line) {                                  // The cells of one row of eight that are wanted now.
        if(epoch_!=jobEpoch_){taken_.fill(-1);return;}
        for(int i=line*inSquare;i<(line+1)*inSquare;++i)if(missing(i)) {
            const int into=window_.at(column(i),row(i));
            tags_[into]=0;taken_[i]=static_cast<int16_t>(into);
        }
    }
    bool missed(const Job& job) const {for(std::size_t i=0;i<missCount_;++i)if(same(misses_[i],job))return true;return false;}
    void miss() {misses_[missNext_]=job_;missNext_=(missNext_+1)%missesKept;missCount_=std::min(missCount_+1,missesKept);plain(job_);}
    // Every cell of the square that is wanted and not there is plain ground, and is not asked for again.
    void plain(const Job& job) {
        job_=job;
        for(int i=0;i<inSquare*inSquare;++i)if(missing(i)) {
            const int32_t c=column(i),r=row(i);
            tags_[window_.at(c,r)]=key(job.zoom,c,r)|blank;
            if(window_.shows(c,r))++arrived_;
        }
    }

    mutable Guard guard_;uint16_t* memory_;std::size_t cells_;
    // Held by the guard. The page's loop alone writes window_ and packs_, so it reads those without.
    std::array<uint64_t,picture::most> tags_{};Window window_;const Packs* packs_=nullptr;uint32_t epoch_=0,version_=0,arrived_=0;
    std::array<Job,missesKept> misses_{};std::size_t missCount_=0,missNext_=0;Job failed_{};uint8_t fails_=0;
    // The page's loop's own.
    uint32_t zooms_=0;char credit_[40]{};uint32_t drawn_=0,looked_=0,cameAt_=0;
    std::array<uint64_t,picture::most> seenTags_{};
    // The card's task's own.
    std::array<uint64_t,picture::most> scan_{};std::array<int16_t,inSquare*inSquare> taken_{};
    Job job_{};uint32_t jobEpoch_=0,seen_=0;int jobStride_=0;std::size_t at_=0;bool busy_=false,tooLong_=false;
    std::array<std::atomic<uint32_t>,5> counts_{};
};

namespace picture {
// Reading a square out of a pack's one file with no room for the whole of it, packed or unpacked: 16 KB of it at a
// time, unpacked into a dictionary that wraps round, and handed on as it comes. Between two pieces the bus the
// card is on is anyone's.
constexpr std::size_t packedBytes=16*1024,dictionaryBytes=32*1024;
// The room to give the dictionary: tinfl copies three bytes at a time, and out of a damaged square may write those few
// past the end before it says so. What it says it wrote is then too much, and the square is bad.
constexpr std::size_t dictionaryRoom=dictionaryBytes+16;
// Inflate has `void begin()` and
//     Step step(const uint8_t* in,std::size_t& inBytes,bool more,uint8_t* dictionary,std::size_t at,std::size_t& outBytes)
// which takes what it can of `in`, writes from dictionary+at on, no further than its end, and says how much of
// each: the way of tinfl_decompress without its flag for an output that does not wrap. `more`: this is not the
// last of the input. Done is said only with the checksum right.
enum class Step : uint8_t {Done,More,Full,Broken};     // More: all of `in` is used. Full: the dictionary's end is reached.
// File has `uint64_t bytes()`, its true size, and `std::size_t read(uint64_t at,uint8_t* into,std::size_t bytes)`,
// which gives how many it got: fewer at the file's end, or because the card failed. Every read asked for begins on
// a block of 512 and is of whole ones. `to(const uint8_t*,std::size_t)` takes the square's bytes, false to stop.
template<class File,class Inflate,class To> Got readSquare(const packs::Pack& pack,const Job& job,File& file,Inflate& inflate,uint8_t* packed,uint8_t* dictionary,To&& to) {
    constexpr std::size_t block=512;
    if(!pack.has(job.zoom,job.column,job.row))return Got::Missing;
    const uint64_t size=file.bytes(),entry=pack.placeAt(job.zoom,job.column,job.row);const std::size_t in=static_cast<std::size_t>(entry%block);
    if(entry+8>size)return Got::Bad;
    if(file.read(entry-in,packed,block)<in+8)return Got::Card;
    packs::Place where;
    if(!packs::place(packed+in,size,where))return Got::Bad;
    inflate.begin();
    std::size_t total=0,at=0,left=where.length;
    for(uint64_t from=where.at;left;) {
        const std::size_t piece=std::min(left,packedBytes);
        if(file.read(from,packed,(piece+block-1)/block*block)<piece)return Got::Card;
        from+=piece;left-=piece;
        for(std::size_t used=0;;) {
            std::size_t took=piece-used,gave=dictionaryBytes-at;
            const Step step=inflate.step(packed+used,took,left>0,dictionary,at,gave);
            if(took>piece-used || gave>dictionaryBytes-at || total+gave>squares::bytes)return Got::Bad;   // More than a square is none.
            if(gave && !to(static_cast<const uint8_t*>(dictionary+at),gave))return Got::Dropped;
            used+=took;total+=gave;at=(at+gave)%dictionaryBytes;
            if(step==Step::Done)return total==squares::bytes?Got::Good:Got::Bad;
            if(step==Step::Broken || (!took && !gave && step==Step::Full))return Got::Bad;
            if(step==Step::More){if(used<piece)return Got::Bad;break;}
        }
    }
    return Got::Bad;                                       // It ended before the square did.
}
// One turn of the card's task: the next square the picture lacks, from the first of its packs that has it good. False
// if it lacks none. Files is a File with `bool open(const packs::Pack&)` and `void close()` beside; close() is called
// for each open() that was true. Only packs in one file are read. Call it only while the card is mounted.
template<class Picture,class Files,class Inflate> bool fillOne(Picture& to,Files& files,Inflate& inflate,uint8_t* packed,uint8_t* dictionary) {
    Job job;
    if(!to.next(job))return false;
    Got got=Got::Missing;bool card=false;
    if(job.packs)for(int i=job.packs->next(job.zoom,job.column,job.row);i>=0;i=job.packs->next(job.zoom,job.column,job.row,i)) {
        const auto& pack=job.packs->pack(static_cast<std::size_t>(i));
        if(!pack.file)continue;
        to.again();
        if(!files.open(pack))got=Got::Card;
        else {got=readSquare(pack,job,files,inflate,packed,dictionary,[&](const uint8_t* bytes,std::size_t count) {return to.put(bytes,count);});files.close();}
        if(got==Got::Good || got==Got::Dropped)break;
        card=card || got==Got::Card;
    }
    to.done(card && got!=Got::Good && got!=Got::Dropped?Got::Card:got);   // A card that failed says nothing of whether the square is there.
    return true;
}
}
}
