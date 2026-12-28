#pragma once
// Node images carried in the handheld's own flash, so that updating the nodes needs no card.
//
// Beside its program the handheld's flash has a part of its own, `nodes`, that tools/node_pack.py
// fills: one sector that says what is there, then each board's image as tools/node_image.py
// signed it. The description of each image is kept as the text that tool wrote, so what reads a
// card's description reads this one (src/node_update_plan.h), and nothing here is trusted: an
// image is offered only once its description, its signature, its length and its SHA-256 have
// been checked as a card's are. This is the part with no flash in it: reading that first sector
// from a buffer, and which of a card's image and the firmware's is offered.
//
// The first sector, low byte first:
//   0    8  "LKNODES1"
//   8    1  how many images, 1 to 8
//   9    3  nought
//   12   4  the pack's length in bytes
//   16  16  for each image: board (1), nought (1), build (2), where the image begins (4), its
//           length (4), where its description begins in this sector (2), its length (2)
//   ...     the descriptions
//   4092 4  CRC-32 of the 4092 bytes before it
// Images begin on a sector, in the order listed, none over another.
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout::nodepack {
inline constexpr char magic[8]={'L','K','N','O','D','E','S','1'};
inline constexpr std::size_t headBytes=4096,most=8,firstEntry=16,entryBytes=16,mostText=1024;
// The part of the flash the pack is in, as the partition table names it.
inline constexpr char partitionName[]="nodes";
inline constexpr uint8_t partitionType=0x40;

struct Entry {
    uint8_t board=0;
    uint16_t build=0;                 // As the pack says: what is offered is what the description says.
    uint32_t imageAt=0,imageBytes=0;
    uint16_t textAt=0,textBytes=0;
};
struct Pack {
    uint8_t count=0;
    uint32_t bytes=0;
    Entry entry[most]{};
    const Entry* of(uint8_t board) const {
        for(std::size_t i=0;i<count;++i)if(entry[i].board==board)return &entry[i];
        return nullptr;
    }
};

inline uint32_t crc32(const uint8_t* bytes,std::size_t length) {
    uint32_t crc=0xFFFFFFFFu;
    for(std::size_t i=0;i<length;++i) {
        crc^=bytes[i];
        for(int bit=0;bit<8;++bit)crc=crc>>1^(crc&1?0xEDB88320u:0);
    }
    return ~crc;
}
namespace detail {
inline uint16_t u16(const uint8_t* at) {return static_cast<uint16_t>(at[0]|at[1]<<8);}
inline uint32_t u32(const uint8_t* at) {return static_cast<uint32_t>(at[0])|static_cast<uint32_t>(at[1])<<8|static_cast<uint32_t>(at[2])<<16|static_cast<uint32_t>(at[3])<<24;}
}
// The first sector of the part, of `room` bytes in all. False unless it is a pack whose every
// image and description lies where it says inside the part: an empty part, another product's
// data and a pack cut short are all refused here. The part is not blank on every board (one that
// carried another product can hold that product's program there, image header and all), so that
// something is there, or looks like an image, counts for nothing: only these eight bytes, the
// check at the sector's end and the lengths, and after them each image's own signature.
inline bool read(const uint8_t* head,std::size_t have,uint32_t room,Pack& out) {
    using detail::u16;using detail::u32;
    if(!head || have<headBytes || std::memcmp(head,magic,sizeof magic))return false;
    if(crc32(head,headBytes-4)!=u32(head+headBytes-4))return false;
    Pack pack;
    pack.count=head[8];pack.bytes=u32(head+12);
    if(!pack.count || pack.count>most || head[9] || head[10] || head[11])return false;
    if(pack.bytes<headBytes || pack.bytes>room)return false;
    const std::size_t textFrom=firstEntry+entryBytes*pack.count;
    uint32_t imagesFrom=headBytes;
    for(std::size_t i=0;i<pack.count;++i) {
        const uint8_t* at=head+firstEntry+entryBytes*i;
        Entry& e=pack.entry[i];
        e.board=at[0];e.build=u16(at+2);e.imageAt=u32(at+4);e.imageBytes=u32(at+8);e.textAt=u16(at+12);e.textBytes=u16(at+14);
        if(!e.board || at[1] || !e.build || !e.imageBytes || !e.textBytes || e.textBytes>mostText)return false;
        for(std::size_t j=0;j<i;++j)if(pack.entry[j].board==e.board)return false;
        if(e.textAt<textFrom || static_cast<std::size_t>(e.textAt)+e.textBytes>headBytes-4)return false;
        if(e.imageAt%headBytes || e.imageAt<imagesFrom || e.imageBytes>pack.bytes || e.imageAt>pack.bytes-e.imageBytes)return false;
        imagesFrom=e.imageAt+e.imageBytes;
    }
    out=pack;
    return true;
}
// The part is read a piece at a time through a small buffer, never mapped whole: `get(at,into,
// bytes)` reads one piece of the part and says whether it did. False for a stretch that is not
// inside the part's `room` bytes or a piece that would not read; `out` is then worth nothing.
inline constexpr std::size_t pieceBytes=1024;
template<typename Get> inline bool inPieces(Get&& get,uint32_t room,uint32_t at,uint8_t* out,std::size_t bytes,uint8_t* piece,std::size_t pieceRoom) {
    if(!out || !piece || !pieceRoom || at>room || bytes>room-at)return false;
    while(bytes) {
        const std::size_t n=bytes<pieceRoom?bytes:pieceRoom;
        if(!get(at,piece,n))return false;
        std::memcpy(out,piece,n);
        out+=n;at+=static_cast<uint32_t>(n);bytes-=n;
    }
    return true;
}
// How many bytes of an image there are to take from `offset`, into `room`: nought at its end.
inline std::size_t take(const Entry& e,uint32_t offset,std::size_t room) {
    if(offset>=e.imageBytes)return 0;
    const uint32_t left=e.imageBytes-offset;
    return left<room?left:room;
}

// Where the image offered for a board is from.
enum class From : uint8_t {Nowhere,Card,Firmware};
// Of a card's image and the firmware's, each found good or not: the later build is offered, and
// the firmware's when they are the same build, so that a card is needed only for a later one.
inline From choose(bool cardGood,uint16_t cardBuild,bool firmwareGood,uint16_t firmwareBuild) {
    if(cardGood && firmwareGood)return cardBuild>firmwareBuild?From::Card:From::Firmware;
    return cardGood?From::Card:firmwareGood?From::Firmware:From::Nowhere;
}
// Whose word the page shows for a board: the one offered, or, with neither good, what is wrong
// with the card's if the card holds anything for that board, else with the firmware's.
inline From shown(From offered,bool cardHasOne,bool firmwareHasOne) {
    return offered!=From::Nowhere?offered:cardHasOne?From::Card:firmwareHasOne?From::Firmware:From::Nowhere;
}
}
