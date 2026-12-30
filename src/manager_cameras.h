#pragma once
// Plate readers as volunteers have put them on a public map, for marks on the manager's own map
// (manager_map.h): the board says where one is mapped, never that one was heard, and never that a place has
// none. The card holds them in one file, maps/cameras.cam, made on a computer. Little-endian:
//
//   bytes 0 to 511     text, key=value lines, filled out with newlines:
//       lookout-cameras=1          the format, first; a number not known here is refused
//       source-date=2026-12-20     the oldest of the extracts it was made from
//       area=MADE-UP COUNTY        up to 39 characters, by whoever made it
//       credit=                    whose data it is
//       cells=  cameras=           entries in the index, and records
//   from byte 512      the index: 12 bytes for each map square of zoom 12 that has a camera, by key: the key
//                      (row*4096+column), its first record and how many. Zeros to a whole 512 bytes.
//   then               the records, 16 bytes each, square by square: x and y as shares of the whole map, the
//                      kind (1 a plate reader; others are passed by), how many ways it looks, five bearings
//                      (degrees from north, halved; 255 for none), and a zero.
//
// cameras:: is the file's own arithmetic. CameraCache keeps the cameras of the zoom 12 squares under a room.
// Nothing here touches a card or a clock: the firmware's reader does the one, and the page says the time.
#include "manager_map.h"
#include "manager_packs.h"
namespace lookout::manager {
namespace cameras {
constexpr std::size_t block=512,entryBytes=12,recordBytes=16;   // The card is read by its own blocks.
constexpr std::size_t areaMost=39,creditMost=39;
constexpr uint8_t zoom=12,plateReader=1,noBearing=255;
struct Header {
    bool any=false;                                        // There is a file, and it is good.
    uint32_t cells=0,cameras=0;char date[11]{},area[areaMost+1]{},credit[creditMost+1]{};
    uint64_t entryAt(uint32_t i) const {return block+uint64_t{i}*entryBytes;}
    uint64_t recordAt(uint32_t i) const {return block+(uint64_t{cells}*entryBytes+block-1)/block*block+uint64_t{i}*recordBytes;}
    uint64_t end() const {return recordAt(cameras);}       // Nothing is asked for from here on.
};
enum class Read : uint8_t {Good,NotAList,OtherFormat,Lacking,Short};
inline uint32_t word(const uint8_t* at) {return uint32_t(at[0])|uint32_t(at[1])<<8|uint32_t(at[2])<<16|uint32_t(at[3])<<24;}
// The file's first 512 bytes, and how long the file is. Good, or why not: its first line is not this list's; a
// format not known here; no date, credit or counts, or counts that cannot be; a file shorter than they say.
inline Read parse(const char* text,std::size_t length,uint64_t fileBytes,Header& out) {
    out=Header{};
    if(length<block)return Read::Short;
    Header h;bool first=true;unsigned got=0;                 // Bits: date, credit, cells, cameras.
    for(std::size_t at=0;at<block;) {
        std::size_t end=at;
        while(end<block && text[end]!='\n')++end;
        std::size_t stop=end;
        while(stop>at && (text[stop-1]=='\r' || text[stop-1]==' '))--stop;
        const char* line=text+at;const std::size_t size=stop-at;
        at=end+1;
        std::size_t equals=0;
        while(equals<size && line[equals]!='=')++equals;
        const char* value=line+equals+1;const std::size_t valueSize=equals<size?size-equals-1:0;
        const auto key=[&](const char* k) {return equals<size && std::strlen(k)==equals && !std::memcmp(line,k,equals);};
        if(first) {
            first=false;
            if(!key("lookout-cameras"))return Read::NotAList;
            if(valueSize!=1 || value[0]!='1')return Read::OtherFormat;
            continue;
        }
        // Into its room in capitals, as the pages draw it; cut where the room ends.
        const auto take=[&](char* into,std::size_t room) {
            std::size_t n=0;
            for(;n<valueSize && n+1<room;++n){const char c=value[n];into[n]=c>='a' && c<='z'?static_cast<char>(c-32):c>=32 && c<127?c:'?';}
            into[n]=0;
        };
        const auto number=[&](uint32_t& into) {
            uint32_t n=0;
            if(!valueSize || valueSize>9)return false;
            for(std::size_t i=0;i<valueSize;++i){if(value[i]<'0' || value[i]>'9')return false;n=n*10+static_cast<uint32_t>(value[i]-'0');}
            into=n;return true;
        };
        if(key("source-date")) {
            bool good=valueSize==10;
            for(std::size_t i=0;good && i<10;++i)good=i==4 || i==7?value[i]=='-':value[i]>='0' && value[i]<='9';
            if(good){take(h.date,sizeof h.date);got|=1;}
        } else if(key("area"))take(h.area,sizeof h.area);
        else if(key("credit")){take(h.credit,sizeof h.credit);if(valueSize)got|=2;}
        else if(key("cells")){if(number(h.cells))got|=4;}
        else if(key("cameras")){if(number(h.cameras))got|=8;}
    }
    if(got!=15 || h.cells>h.cameras || (h.cameras && !h.cells) || h.cells>uint32_t{1}<<(2*zoom))return Read::Lacking;   // A square is there only for its cameras.
    if(h.end()>fileBytes)return Read::Short;
    h.any=true;out=h;
    return Read::Good;
}

// What ABOUT says of the list: how many are mapped, where, and as of when. Kept by whoever shows it.
struct Words {char value[24]{},facts[areaMost+20]{};};
inline void words(const Header& h,Words& out) {
    if(h.cameras<1000)std::snprintf(out.value,sizeof out.value,"%u MAPPED",static_cast<unsigned>(h.cameras));
    else if(h.cameras<1000000)std::snprintf(out.value,sizeof out.value,"%u,%03u MAPPED",static_cast<unsigned>(h.cameras/1000),static_cast<unsigned>(h.cameras%1000));
    else std::snprintf(out.value,sizeof out.value,"%u MAPPED",static_cast<unsigned>(h.cameras));
    std::snprintf(out.facts,sizeof out.facts,"%s%sDATA %s",h.area,h.area[0]?"  ":"",h.date);
}
// ABOUT's lines with the list's among them: whose maps the card holds first, then this, then the packs, since a
// page may have no room for them all. The list's own credit too, unless a map's says the same. `mapCredit` is
// the credit ABOUT gives a map with no pack. Without a list the lines are as they came. How many there are now.
template<class Line> std::size_t about(const Header& h,Words& text,const char* mapCredit,const Packs::Line* lines,std::size_t count,Line* out,std::size_t room) {
    std::size_t n=0,i=0;
    const auto put=[&](const char* label,const char* value,const char* hint) {if(n<room)out[n++]={label,value,hint};};
    bool credited=mapCredit && !std::strcmp(mapCredit,h.credit);
    for(;i<count && !std::strcmp(lines[i].label,"MAP");++i){credited=credited || !std::strcmp(lines[i].value,h.credit);put(lines[i].label,lines[i].value,lines[i].hint);}
    if(h.any) {
        words(h,text);put("PLATE READERS",text.value,text.facts);
        if(!credited)put("READERS BY",h.credit,std::strstr(h.credit,"OPENSTREETMAP")?"OPENSTREETMAP.ORG/COPYRIGHT":"");
    }
    for(;i<count;++i)put(lines[i].label,lines[i].value,lines[i].hint);
    return n;
}
}

// The cameras of the zoom 12 squares under a room, in memory the caller gives: `count` cameras, 2,048 at most,
// and one block of 512 bytes. They are read when the squares wanted are others than those kept, and at no other
// time. Never the whole index: each row of squares is found in it by halving over its blocks.
// Reader has `bool begin()` and `void end()` about a run of reads, and `bool read(uint64_t offset,void* into,
// std::size_t bytes)`: whole blocks but for the file's last.
// A read refused leaves no camera, and nothing is asked of the card for `waitMs`; each refusal after it doubles
// the wait, to `waitMostMs`, until a read is good again. Both are design figures, not measured.
// A list written over is not a read refused: what cannot be is passed by and counted.
template<class Reader> class CameraCache final : public MappedCameras {
public:
    static constexpr std::size_t most=2048;
    static constexpr int mostAcross=6,mostDown=5;          // Zoom 12 squares under the largest room there is, and what hangs over its edges.
    static constexpr uint32_t waitMs=5000,waitMostMs=80000;
    CameraCache(Reader& reader,MappedCamera* memory,std::size_t count,uint8_t* block):reader_(reader),memory_(memory),room_(std::min(count,most)),block_(block) {}
    // The list on the card in now, as its header was read; or a header with nothing in it: no list, or no card.
    // Nothing of the last one is kept.
    void card(const cameras::Header& header) {header_=header;known_=failed_=false;kept_=squares_=0;leftOut_=0;refusals_=0;}
    void forget() {card({});}
    void into(MappedCamera* memory) {memory_=memory;known_=false;}   // Another room for as many: what was kept is no longer this one's.
    const cameras::Header& header() const {return header_;}
    const char* date() const override {return header_.date;}
    bool any() const override {return header_.any;}
    bool whole() const override {return known_ && !failed_ && !leftOut_ && spoiled_==spoiledBefore_;}
    // Said once when it is time to ask again after a refusal: what draws them asks for them again.
    bool due(uint32_t nowMs) override {
        now_=nowMs;
        if(!failed_ || now_-failedAt_<wait_)return false;
        failed_=false;
        return true;
    }
    const MappedCamera* under(squares::Share northWest,squares::Share southEast,std::size_t& count) override {
        count=0;
        if(!header_.any)return nullptr;
        constexpr unsigned down=32-cameras::zoom;
        Part part{static_cast<int>(northWest.x>>down),static_cast<int>(northWest.y>>down),static_cast<int>(southEast.x>>down),static_cast<int>(southEast.y>>down)};
        if(part.east<part.west || part.south<part.north)return nullptr;
        trim(part.west,part.east,mostAcross);trim(part.north,part.south,mostDown);
        if(!known_ || !(part==part_)) {
            if(failed_)return nullptr;
            known_=reader_.begin();
            if(known_){known_=gather(part);reader_.end();}
            if(!known_) {
                ++failures_;failed_=true;failedAt_=now_;wait_=refusals_?std::min(waitMostMs,wait_*2):waitMs;++refusals_;
                kept_=squares_=0;leftOut_=0;
                return nullptr;
            }
            part_=part;refusals_=0;
        }
        count=kept_;
        return memory_;
    }
    std::size_t squaresKept() const {return squares_;}     // Those of the squares wanted that have a camera.
    std::size_t kept() const {return kept_;}
    uint32_t leftOut() const {return leftOut_;}            // Cameras of the squares wanted there was no room for.
    uint32_t reads() const {return reads_;}                // Blocks asked of the card, since the start.
    uint32_t failures() const {return failures_;}          // Runs of reads the card refused.
    uint32_t spoiled() const {return spoiled_;}            // Entries and records that cannot be.
private:
    struct Part {int west=0,north=0,east=0,south=0;bool operator==(const Part& o) const {return west==o.west && north==o.north && east==o.east && south==o.south;}};
    struct Entry {uint32_t key,first,count;};
    static void trim(int& from,int& to,int room) {if(const int over=to-from+1-room;over>0){from+=over/2;to=from+room-1;}}   // Its middle.
    // The file's bytes from `at` on, in the block that holds them. Null: refused, or past the list's end.
    const uint8_t* at(uint64_t at) {
        const uint64_t from=at/cameras::block*cameras::block;
        if(at>=header_.end())return nullptr;
        if(!blockHeld_ || blockAt_!=from) {
            blockHeld_=false;++reads_;
            if(!reader_.read(from,block_,static_cast<std::size_t>(std::min<uint64_t>(cameras::block,header_.end()-from))))return nullptr;
            blockHeld_=true;blockAt_=from;
        }
        return block_+(at-from);
    }
    bool entry(uint32_t i,Entry& out) {
        uint8_t bytes[cameras::entryBytes];
        for(std::size_t have=0;have<sizeof bytes;) {         // One in forty or so lies across two blocks.
            const uint64_t from=header_.entryAt(i)+have;
            const uint8_t* some=at(from);
            if(!some)return false;
            const std::size_t part=std::min<std::size_t>(sizeof bytes-have,cameras::block-from%cameras::block);
            std::memcpy(bytes+have,some,part);have+=part;
        }
        out={cameras::word(bytes),cameras::word(bytes+4),cameras::word(bytes+8)};
        return true;
    }
    // The first entry that begins in the index's block `b`.
    static uint32_t firstIn(uint32_t b) {return static_cast<uint32_t>((uint64_t{b}*cameras::block+cameras::entryBytes-1)/cameras::entryBytes);}
    // False if the card refused a read.
    bool gather(const Part& part) {
        kept_=squares_=0;leftOut_=0;blockHeld_=false;spoiledBefore_=spoiled_;
        Entry found[mostAcross*mostDown];std::size_t count=0;
        uint32_t blocks=header_.cells?1:0;
        if(header_.cells){blocks=static_cast<uint32_t>((uint64_t{header_.cells}*cameras::entryBytes+cameras::block-1)/cameras::block);while(blocks>1 && firstIn(blocks-1)>=header_.cells)--blocks;}
        for(int row=part.north;row<=part.south && blocks;++row) {
            const uint32_t from=static_cast<uint32_t>(row)<<cameras::zoom|static_cast<uint32_t>(part.west),to=static_cast<uint32_t>(row)<<cameras::zoom|static_cast<uint32_t>(part.east);
            // The last block whose first entry is not past the row's first square: by halving.
            uint32_t low=0,high=blocks;Entry e;
            while(high-low>1) {
                const uint32_t middle=low+(high-low)/2;
                if(!entry(firstIn(middle),e))return false;
                if(e.key<=from)low=middle;else high=middle;
            }
            // From there on, no further than a block's entries and the row's own: an index out of order ends here too.
            const uint32_t begin=firstIn(low),end=static_cast<uint32_t>(std::min<uint64_t>(header_.cells,uint64_t{begin}+cameras::block/cameras::entryBytes+1+mostAcross));
            uint32_t before=0;
            for(uint32_t i=begin;i<end && count<std::size(found);++i) {
                if(!entry(i,e))return false;
                if(i>begin && e.key<=before)++spoiled_;    // Out of order: a square may have been passed over.
                before=e.key;
                if(e.key<from)continue;
                if(e.key>to)break;
                if(!e.count || e.first>=header_.cameras || e.count>header_.cameras-e.first){++spoiled_;continue;}
                found[count++]=e;
            }
        }
        // The squares nearest the middle first, so what there is no room for is at the edges.
        const auto far=[&](const Entry& e) {
            const int column=static_cast<int>(e.key&((1u<<cameras::zoom)-1)),row=static_cast<int>(e.key>>cameras::zoom);
            return std::abs(2*column-part.west-part.east)+std::abs(2*row-part.north-part.south);
        };
        std::sort(found,found+count,[&](const Entry& a,const Entry& b) {const int x=far(a),y=far(b);return x!=y?x<y:a.key!=b.key?a.key<b.key:a.first<b.first;});
        // No more records are read than there is room for, good or not: a list written over cannot keep the card busy.
        std::size_t left=room_;
        for(std::size_t i=0;i<count;++i) {
            const uint32_t take=static_cast<uint32_t>(std::min<std::size_t>(left,found[i].count));
            left-=take;leftOut_+=found[i].count-take;
            for(uint32_t r=0;r<take;++r) {
                const uint8_t* bytes=at(header_.recordAt(found[i].first+r));
                if(!bytes)return false;
                keep(bytes,found[i].key);
            }
            squares_+=take>0;
        }
        return true;
    }
    void keep(const uint8_t* bytes,uint32_t key) {
        if(bytes[8]!=cameras::plateReader)return;           // A kind not known here.
        MappedCamera c;c.at={cameras::word(bytes),cameras::word(bytes+4)};
        // In the square it is filed under, or within one share of it, which is all two roundings can differ by.
        const auto within=[](uint32_t share,uint32_t square) {
            const int64_t from=static_cast<int64_t>(square)<<(32-cameras::zoom);
            return share>=from-1 && share<=from+(int64_t{1}<<(32-cameras::zoom));
        };
        if(bytes[9]>c.bearing.size() || !within(c.at.x,key&((1u<<cameras::zoom)-1)) || !within(c.at.y,key>>cameras::zoom)){++spoiled_;return;}
        for(std::size_t i=0;i<bytes[9];++i)if(bytes[10+i]<180)c.bearing[c.bearings++]=bytes[10+i];
        memory_[kept_++]=c;
    }
    Reader& reader_;MappedCamera* memory_;std::size_t room_;uint8_t* block_;cameras::Header header_;
    Part part_;bool known_=false,failed_=false,blockHeld_=false;uint64_t blockAt_=0;
    std::size_t kept_=0,squares_=0;uint32_t now_=0,failedAt_=0,wait_=0,refusals_=0;
    uint32_t leftOut_=0,reads_=0,failures_=0,spoiled_=0,spoiledBefore_=0;
};
}
