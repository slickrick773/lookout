// Writes the whole request WiGLE would get for a recording packed as a zip. Run by wigle_zip_test.py,
// which packs the rows and reads the request back with its own zip reader.
#include "upload_plan.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
using namespace lookout::upload;
static std::string all(const char* path) {std::ifstream f(path,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
int main(int argc,char** argv) {
    if(argc!=5)return 2;                                    // name, recording, packed rows, where to write
    const std::string raw=all(argv[2]),packed=all(argv[3]);
    // The checksum in pieces, as the board reads the card.
    lookout::zip::Contents c;c.rawBytes=static_cast<uint32_t>(raw.size());c.packedBytes=static_cast<uint32_t>(packed.size());
    for(std::size_t at=0;at<raw.size();at+=16384)
        c.crc=lookout::zip::crc32(c.crc,reinterpret_cast<const uint8_t*>(raw.data())+at,std::min<std::size_t>(16384,raw.size()-at));
    const std::string text="wigle_name=made_up_name\nwigle_token=made_up_token\n";
    Keys keys;parseKeys(text.data(),text.size(),keys);
    const Request r=wigleRequest(keys,argv[1],c.packedBytes,&c);assert(r.ok());
    // Sizes that do not agree, or a name too short to be one, make no request.
    assert(!wigleRequest(keys,argv[1],c.packedBytes+1,&c).ok() && !wigleRequest(keys,"a",c.packedBytes,&c).ok());
    std::ofstream out(argv[4],std::ios::binary);
    out.write(r.head,static_cast<std::streamsize>(r.headBytes));out.write(r.before,static_cast<std::streamsize>(r.beforeBytes));
    out<<packed;out.write(r.after,static_cast<std::streamsize>(r.afterBytes));
    return out.good()?0:1;
}
