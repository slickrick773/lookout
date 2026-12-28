// Node images in the handheld's own flash, at the desk: the first sector read from a buffer, and
// which of a card's image and the firmware's is offered. With a file named, that file is read as
// a pack and what it holds is printed, for tests/node_pack_test.py to set beside what it packed.
#include "node_pack.h"
#include "node_update_plan.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using namespace lookout;
using namespace lookout::nodepack;
namespace {
void put16(std::vector<uint8_t>& b,std::size_t at,uint32_t v) {b[at]=static_cast<uint8_t>(v);b[at+1]=static_cast<uint8_t>(v>>8);}
void put32(std::vector<uint8_t>& b,std::size_t at,uint32_t v) {put16(b,at,v);put16(b,at+2,v>>16);}
void seal(std::vector<uint8_t>& b) {put32(b,headBytes-4,crc32(b.data(),headBytes-4));}
std::string description(unsigned board,unsigned build,unsigned long size) {
    char head[96];std::snprintf(head,sizeof head,"lookout_node_update=1\nboard=%u\nbuild=%u\nsize=%lu\n",board,build,size);
    return std::string(head)+"sha256="+std::string(64,'a')+"\nsignature="+std::string(128,'b')+"\n";
}
struct Made {unsigned board,build;uint32_t imageAt,imageBytes;};
// A first sector as tools/node_pack.py lays it out.
std::vector<uint8_t> sector(const std::vector<Made>& images,uint32_t whole) {
    std::vector<uint8_t> b(headBytes,0xFF);
    std::memcpy(b.data(),magic,8);b[8]=static_cast<uint8_t>(images.size());b[9]=b[10]=b[11]=0;put32(b,12,whole);
    std::size_t text=firstEntry+entryBytes*images.size();
    for(std::size_t i=0;i<images.size();++i) {
        const std::string d=description(images[i].board,images[i].build,images[i].imageBytes);
        const std::size_t at=firstEntry+entryBytes*i;
        b[at]=static_cast<uint8_t>(images[i].board);b[at+1]=0;put16(b,at+2,images[i].build);put32(b,at+4,images[i].imageAt);put32(b,at+8,images[i].imageBytes);
        put16(b,at+12,static_cast<uint32_t>(text));put16(b,at+14,static_cast<uint32_t>(d.size()));
        std::memcpy(b.data()+text,d.data(),d.size());text+=d.size();
    }
    seal(b);
    return b;
}
int listed(const char* path) {
    std::FILE* file=std::fopen(path,"rb");
    if(!file)return 2;
    std::vector<uint8_t> data;uint8_t block[4096];
    for(std::size_t n;(n=std::fread(block,1,sizeof block,file))>0;)data.insert(data.end(),block,block+n);
    std::fclose(file);
    Pack pack;
    if(!read(data.data(),data.size(),static_cast<uint32_t>(data.size()),pack) || pack.bytes!=data.size())return 1;
    for(std::size_t i=0;i<pack.count;++i) {
        const Entry& e=pack.entry[i];
        nodeupdate::Image said;
        // The description is the one a card would hold, and says what the pack's own line says.
        if(!nodeupdate::parseDescription(reinterpret_cast<const char*>(data.data())+e.textAt,e.textBytes,said))return 1;
        if(said.board!=e.board || said.build!=e.build || said.size!=e.imageBytes)return 1;
        std::printf("board=%u build=%u image_at=%lu image_bytes=%lu text_at=%u text_bytes=%u\n",e.board,e.build,static_cast<unsigned long>(e.imageAt),static_cast<unsigned long>(e.imageBytes),e.textAt,e.textBytes);
    }
    return 0;
}
}
int main(int argc,char** argv) {
    if(argc>1)return listed(argv[1]);
    const uint32_t room=0x3E0000;
    // Two images, as a release has them: each begins on a sector, the pack ends with the last.
    const std::vector<Made> two{{1,21,4096,1456096},{2,21,1462272,1482496}};
    const uint32_t whole=1462272+1482496;
    {
        const auto good=sector(two,whole);
        Pack pack;
        assert(read(good.data(),good.size(),room,pack) && pack.count==2 && pack.bytes==whole);
        const Entry* xiao=pack.of(1);const Entry* dongle=pack.of(2);
        assert(xiao && dongle && !pack.of(3) && !pack.of(0));
        assert(xiao->build==21 && xiao->imageAt==4096 && xiao->imageBytes==1456096 && dongle->imageAt==1462272 && dongle->imageBytes==1482496);
        // Each description is the text a card's file holds, and reads as one.
        nodeupdate::Image said;
        assert(nodeupdate::parseDescription(reinterpret_cast<const char*>(good.data())+dongle->textAt,dongle->textBytes,said));
        assert(said.board==2 && said.build==21 && said.size==1482496 && said.sha256[0]==0xaa && said.signature[63]==0xbb);
        // An image is handed over in pieces, the last one short, and nothing after its end.
        assert(take(*xiao,0,16384)==16384 && take(*xiao,1456096-100,16384)==100 && take(*xiao,1456096,16384)==0 && take(*xiao,0xFFFFFFFFu,16384)==0 && take(*xiao,5,0)==0);
        // A part exactly as large as the pack takes it; one a byte smaller does not.
        assert(read(good.data(),good.size(),whole,pack) && !read(good.data(),good.size(),whole-1,pack));
        // Less than the whole first sector, or none of it, is not a pack.
        assert(!read(good.data(),headBytes-1,room,pack) && !read(nullptr,headBytes,room,pack));
    }
    // What is refused: an empty part, a changed byte, and every line that points outside the pack.
    {
        Pack pack;pack.count=7;
        const std::vector<uint8_t> blank(headBytes,0xFF),noughts(headBytes,0);
        assert(!read(blank.data(),blank.size(),room,pack) && !read(noughts.data(),noughts.size(),room,pack) && pack.count==7);   // Nothing is written on a refusal.
        for(const std::size_t at:{std::size_t(0),std::size_t(8),std::size_t(13),std::size_t(20),std::size_t(60),std::size_t(3000),headBytes-1}) {
            auto b=sector(two,whole);b[at]^=1;
            assert(!read(b.data(),b.size(),room,pack));
        }
        auto refused=[&](std::vector<uint8_t> b){seal(b);return !read(b.data(),b.size(),room,pack);};
        auto with=[&](std::size_t at,uint8_t value){auto b=sector(two,whole);b[at]=value;return b;};
        auto with16=[&](std::size_t at,uint32_t value){auto b=sector(two,whole);put16(b,at,value);return b;};
        auto with32=[&](std::size_t at,uint32_t value){auto b=sector(two,whole);put32(b,at,value);return b;};
        const std::size_t first=firstEntry,second=firstEntry+entryBytes;
        assert(!refused(sector(two,whole)));                                              // Sealed again unchanged, it is still good.
        assert(refused(with(8,0)) && refused(with(8,9)) && refused(with(9,1)) && refused(with(11,1)));          // No image, too many, a byte that must be nought.
        assert(refused(with32(12,headBytes-1)) && refused(with32(12,room+1)) && refused(with32(12,whole-1)));   // Shorter than a sector, longer than the part, shorter than its last image.
        assert(refused(with(first,0)) && refused(with(first+1,1)) && refused(with(second,1)));                  // No board, a byte that must be nought, two images for one board.
        assert(refused(with16(first+2,0)) && refused(with32(first+8,0)));                                       // No build, no image.
        assert(refused(with32(first+4,4097)) && refused(with32(first+4,0)));                                    // Not on a sector, in the first sector.
        assert(refused(with32(second+4,1458176)) && refused(with32(second+8,1482497)));                         // Over the image before it, past the end.
        assert(refused(with32(second+8,0xFFFFFFF0u)));                                                          // A length that would wrap.
        assert(refused(with16(first+12,firstEntry+entryBytes*2-1)) && refused(with16(first+12,headBytes-8)));   // A description over the lines, or over the check at the end.
        assert(refused(with16(first+14,0)) && refused(with16(first+14,mostText+1)));
    }
    // The part is not blank on every board: one that carried another product can hold that product's
    // program there. A whole, plausible program image at the part's start is no pack, whatever is said
    // of it: not for being there, not with the pack's eight bytes written over its start, not with the
    // check at the sector's end made right for it too.
    {
        std::vector<uint8_t> program(headBytes);
        uint32_t x=0x2545F491u;
        for(auto& byte:program){x^=x<<13;x^=x>>17;x^=x<<5;byte=static_cast<uint8_t>(x>>24);}
        // The header a bootloader takes: the mark, six segments, flash mode and size, where it starts, the
        // chip, a hash to follow; then the first segment's place and length, and the program's own mark.
        const uint8_t header[24]={0xE9,6,0x02,0x4F,0x00,0x10,0x80,0x40,0xEE,0,0,0,0x17,0,0,0,0,0,0,0,0,0,0,1};
        std::memcpy(program.data(),header,sizeof header);
        put32(program,24,0x42000020u);put32(program,28,0x00120000u);put32(program,32,0xABCD5432u);
        Pack pack;pack.count=7;pack.bytes=99;
        assert(!read(program.data(),program.size(),room,pack) && pack.count==7 && pack.bytes==99);
        auto named=program;std::memcpy(named.data(),magic,sizeof magic);
        assert(!read(named.data(),named.size(),room,pack));
        seal(named);
        assert(crc32(named.data(),headBytes-4)==(named[headBytes-4]|named[headBytes-3]<<8|named[headBytes-2]<<16|static_cast<uint32_t>(named[headBytes-1])<<24));
        assert(!read(named.data(),named.size(),room,pack) && pack.count==7 && pack.bytes==99);
        // And a good first sector left from before with another program written over the part after it is
        // still a pack here: what refuses that one is each image's signature and SHA-256 (node_update_run.h).
        const auto left=sector(two,whole);
        assert(read(left.data(),left.size(),room,pack) && pack.count==2);
    }
    // A stretch of the part comes through a small buffer a piece at a time, and only from inside the part.
    {
        std::vector<uint8_t> part(10000);
        for(std::size_t i=0;i<part.size();++i)part[i]=static_cast<uint8_t>(i*7+i/256);
        const uint32_t size=static_cast<uint32_t>(part.size());
        std::size_t calls=0,largest=0;long failAt=-1;
        auto get=[&](uint32_t at,uint8_t* into,std::size_t bytes) {
            ++calls;if(bytes>largest)largest=bytes;
            if(failAt>=0 && at<=static_cast<uint32_t>(failAt) && static_cast<uint32_t>(failAt)<at+bytes)return false;
            assert(at+bytes<=part.size());
            std::memcpy(into,part.data()+at,bytes);return true;
        };
        uint8_t piece[pieceBytes];std::vector<uint8_t> out(4000,0xAA);
        assert(inPieces(get,size,3000,out.data(),3500,piece,sizeof piece) && calls==4 && largest==pieceBytes);
        assert(!std::memcmp(out.data(),part.data()+3000,3500) && out[3500]==0xAA);                     // Just what was asked, and nothing after it.
        calls=0;assert(inPieces(get,size,9000,out.data(),1000,piece,sizeof piece) && calls==1 && !std::memcmp(out.data(),part.data()+9000,1000));   // To the part's last byte.
        calls=0;assert(inPieces(get,size,0,out.data(),0,piece,sizeof piece) && calls==0);
        calls=0;assert(inPieces(get,size,100,out.data(),300,piece,64) && calls==5 && largest==pieceBytes);   // A smaller buffer, more pieces.
        calls=0;
        assert(!inPieces(get,size,9000,out.data(),1001,piece,sizeof piece) && !inPieces(get,size,size+1,out.data(),0,piece,sizeof piece));   // Past the part's end.
        assert(!inPieces(get,size,0xFFFFFF00u,out.data(),512,piece,sizeof piece));                          // A place that would wrap.
        assert(!inPieces(get,size,0,nullptr,10,piece,sizeof piece) && !inPieces(get,size,0,out.data(),10,nullptr,sizeof piece) && !inPieces(get,size,0,out.data(),10,piece,0));
        assert(calls==0);                                                                                   // None of those reached the flash.
        failAt=5000;assert(!inPieces(get,size,3000,out.data(),3500,piece,sizeof piece) && calls==2);        // A piece that would not read ends it there.
    }
    // Eight images at most, each on its own sector.
    {
        std::vector<Made> eight;
        for(unsigned i=0;i<most;++i)eight.push_back({i+1,100+i,static_cast<uint32_t>(headBytes*(i+1)),4096});
        const auto b=sector(eight,static_cast<uint32_t>(headBytes*(most+1)));
        Pack pack;
        assert(read(b.data(),b.size(),room,pack) && pack.count==most && pack.of(8)->build==107);
    }
    // Which is offered: the later build, the firmware's when they are the same, whichever is good.
    assert(choose(false,0,false,0)==From::Nowhere && choose(true,21,false,0)==From::Card && choose(false,0,true,21)==From::Firmware);
    assert(choose(true,21,true,21)==From::Firmware && choose(true,22,true,21)==From::Card && choose(true,20,true,21)==From::Firmware);
    assert(choose(false,99,true,21)==From::Firmware && choose(true,21,false,99)==From::Card);          // A build that was not found good counts for nothing.
    // With neither good the page says what is wrong with the card's, if the card holds one, else with the firmware's.
    assert(shown(From::Firmware,true,true)==From::Firmware && shown(From::Card,false,true)==From::Card);
    assert(shown(From::Nowhere,true,true)==From::Card && shown(From::Nowhere,false,true)==From::Firmware && shown(From::Nowhere,false,false)==From::Nowhere);
    // The CRC is the one zlib and the tool use.
    assert(crc32(reinterpret_cast<const uint8_t*>("123456789"),9)==0xCBF43926u);
    std::printf("node pack: a first sector read from a buffer, every line outside the pack refused, another product's program at the part's start refused, the part read in small pieces, pieces of an image, and which of card and firmware is offered\n");
}
