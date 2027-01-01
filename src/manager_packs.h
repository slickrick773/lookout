#pragma once
// Map packs: what a card's maps folder holds, by region. A pack is a folder of its own inside it,
// `<maps>/<folder>/<zoom>/<column>/<row>.565` with `<maps>/<folder>/pack.txt`, a manifest of a few lines of
// key=value that tools/map_pack.py writes and checks:
//
//     lookout-map-pack=1          the format, first; a number not known here is refused
//     name=MADE-UP TOWN           up to 24 characters
//     south= west= north= east=   degrees; the pack holds every square that box touches
//     zooms=11-16                 numbers and ranges, with commas
//     squares= bytes=             how many squares, and what they come to
//     source-date=2026-12-20      the day the map's data is from
//     style=                      how it is drawn
//     credit=                     the line the page must show
//
// Each pack keeps its own squares, so two that share an edge never write over one another, a pack is taken
// off a card by deleting its folder, and a folder holds no more than its own region's columns. The board reads
// the manifests once for each mount of a card (Packs::clear() before another's): a square is then asked only of the packs whose bounds hold it, those that
// hold all of it first and of those the newest (Packs::next), and one that no pack holds costs the card nothing. A pack.txt in the maps folder itself says the same
// of squares kept there. Squares there with no manifest, as cards had before packs, are "loose": any place,
// asked last, as they always were.
//
// Or a pack is one file, `<maps>/<name>.map`, as `tools/map_pack.py pack` makes it: the same manifest with a 2 in
// its first line, filled out to 1,024 bytes; then for every square its box touches, zoom by zoom from the lowest,
// rows from the north and in each the columns from the west, 8 bytes that say where it is; then the squares packed.
//
// Nothing here touches a card: the firmware reads each manifest and hands its bytes over.
#include "manager_map.h"
#include <cstdlib>
namespace lookout::manager {
namespace packs {
constexpr unsigned format=1,oneFile=2;                 // A folder's, and a file's.
constexpr std::size_t manifestMost=1024;               // A manifest's bytes, at most: what is read of one.
constexpr std::size_t most=16;                         // Packs kept. More on a card are counted and passed by.
constexpr std::size_t nameMost=24,folderMost=24,creditMost=39,styleMost=16;
constexpr uint8_t deep=squares::deepest;               // Bounds are kept as squares at this zoom, and halved for the others.

struct Pack {
    char folder[folderMost+1]{};                       // Inside the maps folder; empty for the maps folder's own squares.
    char name[nameMost+1]{},credit[creditMost+1]{},date[11]{},style[styleMost+1]{};
    uint32_t zooms=0;                                  // Bit z set: it has zoom z.
    uint32_t west=0,north=0,east=0,south=0;            // Columns west to east and rows north to south, at the deepest zoom.
    uint32_t squares=0;uint64_t bytes=0;               // As its manifest says; not counted on the card.
    bool file=false;                                   // One file, `folder` its name without the .map.
    bool has(uint8_t zoom,uint32_t column,uint32_t row) const {
        if(zoom>deep || !(zooms>>zoom&1))return false;
        const unsigned down=deep-zoom;
        return column>=west>>down && column<=east>>down && row>=north>>down && row<=south>>down;
    }
    // It has all of the square's ground. At its edge a pack's squares run on past what was drawn, and are bare there.
    bool whole(uint8_t zoom,uint32_t column,uint32_t row) const {
        if(!has(zoom,column,row))return false;
        const unsigned down=deep-zoom;
        return column<<down>=west && ((column+1)<<down)-1<=east && row<<down>=north && ((row+1)<<down)-1<=south;
    }
    // Where in a pack's one file the eight bytes for a square are, for a square it has().
    uint64_t placeAt(uint8_t zoom,uint32_t column,uint32_t row) const {
        uint64_t before=0;
        for(unsigned z=0;z<=zoom;++z) {
            if(!(zooms>>z&1))continue;
            const unsigned down=deep-z;
            const uint64_t across=(east>>down)-(west>>down)+1;
            if(z<zoom)before+=across*((south>>down)-(north>>down)+1);
            else before+=across*(row-(north>>down))+(column-(west>>down));
        }
        return manifestMost+before*8;
    }
    bool holds(squares::Share at) const {              // The place is inside its bounds, at any zoom.
        const uint32_t column=at.x>>(32-deep),row=at.y>>(32-deep);
        return column>=west && column<=east && row>=north && row<=south;
    }
};

// Whether a folder in the maps folder may be a pack's: not a zoom's number, not hidden, and no longer than is kept.
inline bool folderNamed(const char* name) {
    if(!name || !name[0] || name[0]=='.')return false;
    std::size_t length=0;bool digits=true;
    for(const char* c=name;*c;++c,++length)digits=digits && *c>='0' && *c<='9';
    return length<=folderMost && !digits;
}

// Whether a file in the maps folder may be a pack: `<name>.map`, the name as a folder's would be. Its length, or 0.
inline std::size_t fileNamed(const char* name) {
    const std::size_t length=name?std::strlen(name):0;
    if(length<5 || length>folderMost+4 || std::strcmp(name+length-4,".map"))return 0;
    char base[folderMost+1];std::memcpy(base,name,length-4);base[length-4]=0;
    return folderNamed(base)?length-4:0;
}
// Eight bytes of a pack's list: the block of 512 its square begins on, and its packed length. False if they can be
// no square's: a list cut short or written over must not send a read anywhere, or past its room.
struct Place {uint64_t at=0;uint32_t length=0;};
inline bool place(const uint8_t bytes[8],uint64_t fileBytes,Place& out) {
    const auto whole=[&](int i) {return uint32_t(bytes[i])|uint32_t(bytes[i+1])<<8|uint32_t(bytes[i+2])<<16|uint32_t(bytes[i+3])<<24;};
    out.at=uint64_t(whole(0))*512;out.length=whole(4);
    return out.at>=manifestMost && out.length && out.length<=squares::bytes && out.at+out.length<=fileBytes;
}

enum class Read : uint8_t {Good,NotAPack,OtherFormat,Lacking,NoBox};
// One manifest's text. Good, or why not: its first line is not a pack's; a format not known here; no name,
// bounds or zooms; bounds that are no box on the map. The counts, the date, the style and the credit are
// taken if they are there. Words are kept in capitals, as the pages draw them.
inline Read parse(const char* text,std::size_t length,Pack& out,unsigned form=format) {
    out=Pack{};out.file=form==oneFile;
    length=std::min(length,manifestMost);
    double degrees[4]{};bool first=true;unsigned got=0;                 // Bits: name, south, west, north, east, zooms.
    static constexpr const char* bounds[4]={"south","west","north","east"};
    for(std::size_t at=0;at<length;) {
        std::size_t end=at;
        while(end<length && text[end]!='\n')++end;
        std::size_t stop=end;
        while(stop>at && (text[stop-1]=='\r' || text[stop-1]==' '))--stop;
        const char* line=text+at;const std::size_t size=stop-at;
        at=end+1;
        if(!size || line[0]=='#')continue;
        std::size_t equals=0;
        while(equals<size && line[equals]!='=')++equals;
        if(equals>=size)return first?Read::NotAPack:Read::Lacking;
        const std::size_t keySize=equals,valueSize=size-equals-1;const char* value=line+equals+1;
        const auto key=[&](const char* k) {return std::strlen(k)==keySize && !std::memcmp(line,k,keySize);};
        // A value into its room, in capitals; cut where the room ends.
        const auto take=[&](char* into,std::size_t room) {
            std::size_t n=0;
            for(;n<valueSize && n+1<room;++n){const char c=value[n];into[n]=c>='a' && c<='z'?static_cast<char>(c-32):c>=32 && c<127?c:'?';}
            into[n]=0;
        };
        char number[32];
        const std::size_t n=std::min(valueSize,sizeof number-1);std::memcpy(number,value,n);number[n]=0;
        if(first) {
            first=false;
            if(!key("lookout-map-pack"))return Read::NotAPack;
            if(std::strtoul(number,nullptr,10)!=form)return Read::OtherFormat;
            continue;
        }
        if(key("name")){if(valueSize && valueSize<=nameMost){take(out.name,sizeof out.name);got|=1;}}
        else if(key("credit"))take(out.credit,sizeof out.credit);
        else if(key("style"))take(out.style,sizeof out.style);
        else if(key("source-date"))take(out.date,sizeof out.date);
        else if(key("squares"))out.squares=static_cast<uint32_t>(std::strtoul(number,nullptr,10));
        else if(key("bytes"))out.bytes=std::strtoull(number,nullptr,10);
        else if(key("zooms")) {
            // Numbers and ranges: 11-16, or 8,11-16.
            uint32_t zooms=0;bool good=valueSize>0;
            for(std::size_t i=0;i<valueSize && good;) {
                unsigned low=0,high=0;std::size_t digits=0;
                while(i<valueSize && value[i]==' ')++i;
                for(;i<valueSize && value[i]>='0' && value[i]<='9' && digits<3;++i,++digits)low=low*10+static_cast<unsigned>(value[i]-'0');
                good=digits>0;high=low;
                if(good && i<valueSize && value[i]=='-') {
                    ++i;high=0;digits=0;
                    for(;i<valueSize && value[i]>='0' && value[i]<='9' && digits<3;++i,++digits)high=high*10+static_cast<unsigned>(value[i]-'0');
                    good=digits>0;
                }
                while(i<valueSize && value[i]==' ')++i;
                good=good && low<=high && high<=deep && (i>=valueSize || value[i]==',');
                if(good)for(unsigned z=low;z<=high;++z)zooms|=1u<<z;
                ++i;
            }
            if(good && zooms){out.zooms=zooms;got|=32;}
        } else for(int b=0;b<4;++b)if(key(bounds[b])) {
            char* after=nullptr;degrees[b]=std::strtod(number,&after);
            if(after!=number && !*after)got|=2u<<b;
        }
    }
    if(first)return Read::NotAPack;
    if(got!=63)return Read::Lacking;
    const double south=degrees[0],west=degrees[1],north=degrees[2],east=degrees[3];
    if(!(south>=-squares::furthest && south<north && north<=squares::furthest && west>=-180 && west<east && east<=180))return Read::NoBox;
    // Every square the box touches, as the tool that drew them counts: worked out once, at the deepest zoom.
    const auto corner=[](double x) {const double last=static_cast<double>(squares::across(deep)-1),s=std::floor(x/squares::side);return static_cast<uint32_t>(s<0?0:s>last?last:s);};
    const auto top=squares::world(north,west,deep),bottom=squares::world(south,east,deep);
    out.west=corner(top.x);out.north=corner(top.y);out.east=corner(bottom.x);out.south=corner(bottom.y);
    return Read::Good;
}

// How much, in a few characters: 1.35 GB, 370 MB, 900 KB. Whole numbers only: no arithmetic the chip lacks.
inline void sizeText(char* out,std::size_t room,uint64_t bytes) {
    if(bytes>=1000000000ull)std::snprintf(out,room,"%lu.%02lu GB",static_cast<unsigned long>(bytes/1000000000ull),static_cast<unsigned long>(bytes%1000000000ull/10000000ull));
    else if(bytes>=1000000ull)std::snprintf(out,room,"%lu MB",static_cast<unsigned long>(bytes/1000000ull));
    else std::snprintf(out,room,"%lu KB",static_cast<unsigned long>(bytes/1000ull));
}
// Which zooms, in a few characters: Z11-16, or with gaps Z8-16 (5).
inline void zoomsText(char* out,std::size_t room,uint32_t zooms) {
    int low=-1,high=-1,count=0;
    for(int z=0;z<=deep;++z)if(zooms>>z&1){if(low<0)low=z;high=z;++count;}
    if(low<0)std::snprintf(out,room,"NO ZOOM");
    else if(low==high)std::snprintf(out,room,"Z%d",low);
    else if(count==high-low+1)std::snprintf(out,room,"Z%d-%d",low,high);
    else std::snprintf(out,room,"Z%d-%d (%d)",low,high,count);
}
}

class Packs final : public Cover {
public:
    using Pack=packs::Pack;
    // One pack's manifest, as read from `<maps>/<folder>/pack.txt`; the folder empty for the maps folder's own.
    // Kept if it is good and there is room; counted either way.
    // A pack in one file is added by its name without the .map, as oneFile, and with what the file takes on the card.
    packs::Read add(const char* folder,const char* text,std::size_t length,unsigned form=packs::format,uint64_t takes=0) {
        Pack pack;
        const auto read=packs::parse(text,length,pack,form);
        if(read!=packs::Read::Good){++refused_;return read;}
        if(count_>=packs::most){++over_;return read;}
        std::snprintf(pack.folder,sizeof pack.folder,"%s",folder?folder:"");
        if(takes)pack.bytes=takes;
        packs_[count_++]=pack;lines_=0;
        return read;
    }
    // Squares in the maps folder with no manifest: which zooms have a folder, and the credit beside them.
    void loose(uint32_t zooms,const char* credit) {
        looseZooms_=zooms;lines_=0;
        std::size_t n=0;
        for(;credit && credit[n] && n+1<sizeof looseCredit_;++n)looseCredit_[n]=credit[n]>='a' && credit[n]<='z'?static_cast<char>(credit[n]-32):credit[n];
        looseCredit_[n]=0;
    }
    // Another card is in: nothing of the last one's is kept, its counts and its lines neither.
    void clear() {count_=0;refused_=over_=looseZooms_=0;looseCredit_[0]=0;lines_=0;holding_[0]=0;}
    std::size_t count() const {return count_;}
    const Pack& pack(std::size_t i) const {return packs_[i];}
    uint32_t refused() const {return refused_;}        // Manifests that were not good.
    uint32_t over() const {return over_;}              // Good ones there was no room for.
    uint32_t looseZooms() const {return looseZooms_;}
    uint32_t zooms() const {uint32_t all=looseZooms_;for(std::size_t i=0;i<count_;++i)all|=packs_[i].zooms;return all;}
    uint64_t squares() const {uint64_t all=0;for(std::size_t i=0;i<count_;++i)all+=packs_[i].squares;return all;}
    uint64_t bytes() const {uint64_t all=0;for(std::size_t i=0;i<count_;++i)all+=packs_[i].bytes;return all;}
    // The packs that say they have this square, one at a time: those with all of its ground first, of those the
    // newest data, and then as they were found. The one after `after`, or -1: begin with -1, and ask again while a
    // pack's own file turns out not to be there.
    int next(uint8_t zoom,uint32_t column,uint32_t row,int after=-1) const {
        // True if `a` is asked before `b`.
        const auto before=[&](int a,int b) {
            const Pack& p=packs_[static_cast<std::size_t>(a)];const Pack& q=packs_[static_cast<std::size_t>(b)];
            const bool one=p.whole(zoom,column,row),other=q.whole(zoom,column,row);
            if(one!=other)return one;
            const int newer=std::strcmp(p.date,q.date);           // 2026-12-20: as words they are in order.
            return newer?newer>0:a<b;
        };
        int best=-1;
        for(int i=0;i<static_cast<int>(count_);++i)
            if(packs_[static_cast<std::size_t>(i)].has(zoom,column,row) && (after<0 || before(after,i)) && (best<0 || before(i,best)))best=i;
        return best;
    }
    // The first pack that holds a place, or -1.
    int at(squares::Share place) const {
        for(std::size_t i=0;i<count_;++i)if(packs_[i].holds(place))return static_cast<int>(i);
        return -1;
    }
    // Cover: what there is at a place. Loose squares have no bounds, so they may be anywhere.
    uint32_t zoomsAt(squares::Share place) const override {
        uint32_t zooms=looseZooms_;
        for(std::size_t i=0;i<count_;++i)if(packs_[i].holds(place))zooms|=packs_[i].zooms;
        return zooms;
    }
    const char* creditAt(squares::Share place) const override {
        const int i=at(place);
        return i>=0?packs_[i].credit:looseCredit_;
    }

    // For a page that lists what the card holds (ABOUT): a line each, a caption, a value and a word under it.
    // First whose maps these are, each credit once; then loose squares; then the packs, by name, with their
    // zooms, their data's day and their size. No more than `linesMost`: the last then says how many more.
    struct Line {const char* label,*value,*hint;};
    static constexpr std::size_t linesMost=7,creditsMost=2;
    std::size_t lines(const Line** out) {
        if(!lines_ && (count_ || looseZooms_))compose();
        *out=line_;
        return lines_;
    }
    // One line of what the card holds, for where no map holds the place: "CARD HOLDS 2 MAP PACKS: SEE ABOUT".
    const char* holding() {
        if(count_)std::snprintf(holding_,sizeof holding_,"THE CARD HOLDS %u MAP PACK%s: SETTINGS, ABOUT",static_cast<unsigned>(count_),count_==1?"":"S");
        else holding_[0]=0;
        return holding_;
    }
private:
    void compose() {
        lines_=0;
        static constexpr const char* terms="OPENSTREETMAP.ORG/COPYRIGHT";
        const auto credited=[&](const char* credit) {
            if(!credit[0])return;
            for(std::size_t i=0;i<lines_;++i)if(!std::strcmp(line_[i].value,credit))return;
            if(lines_<creditsMost)line_[lines_++]={"MAP",credit,std::strstr(credit,"OPENSTREETMAP")?terms:""};
        };
        for(std::size_t i=0;i<count_;++i)credited(packs_[i].credit);
        if(looseZooms_)credited(looseCredit_);
        if(looseZooms_ && count_) {                       // Beside packs, the squares with no manifest are said too.
            packs::zoomsText(looseFacts_,sizeof looseFacts_,looseZooms_);
            line_[lines_++]={"MAP SQUARES","NO MANIFEST",looseFacts_};
        }
        const std::size_t room=linesMost-lines_;
        const std::size_t shown=count_<=room?count_:room-1;
        for(std::size_t i=0;i<shown;++i) {
            const Pack& p=packs_[i];char zooms[16],size[12];
            packs::zoomsText(zooms,sizeof zooms,p.zooms);packs::sizeText(size,sizeof size,p.bytes);
            std::snprintf(label_[i],sizeof label_[i],"PACK %u",static_cast<unsigned>(i+1));
            std::snprintf(facts_[i],sizeof facts_[i],"%s  DATA %s  %s",zooms,p.date[0]?p.date:"UNDATED",p.bytes?size:"SIZE NOT SAID");
            line_[lines_++]={label_[i],p.name,facts_[i]};
        }
        if(shown<count_) {
            std::snprintf(more_,sizeof more_,"%u MORE",static_cast<unsigned>(count_-shown));
            char size[12];packs::sizeText(size,sizeof size,bytes());
            std::snprintf(moreFacts_,sizeof moreFacts_,"%u PACKS IN ALL, %s",static_cast<unsigned>(count_),size);
            line_[lines_++]={"PACKS",more_,moreFacts_};
        }
    }
    std::array<Pack,packs::most> packs_{};std::size_t count_=0;uint32_t refused_=0,over_=0,looseZooms_=0;char looseCredit_[packs::creditMost+1]{};
    Line line_[linesMost]{};std::size_t lines_=0;
    char label_[linesMost][12]{},facts_[linesMost][56]{},looseFacts_[16]{},more_[16]{},moreFacts_[48]{},holding_[56]{};
};
}
