// The board's side of its own update, as a program at the desk: src/manager_ota.h's check of a card's two
// files (examine), with the key of the header it was built with. tests/board_image_test.py builds it once for
// each header (a key made for the test, another, and the tracked placeholder) and hands it what
// tools/board_image.py wrote. The chip's part is stood in for by openssl: the SHA-256 of the image, and the
// ECDSA check over what manager_ota.h says is signed (signedBytes), with the 65 bytes of the header.
//   board-image-device DESCRIPTION IMAGE SLOT_BYTES WORK_FOLDER   ->  prints why=<the Why number>, and exits 0
#include "manager_ota.h"
#include "board_update_key.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
using namespace lookout::manager::ota;
namespace {
std::vector<uint8_t> slurp(const std::string& path,bool& there) {
    std::vector<uint8_t> out;std::FILE* f=std::fopen(path.c_str(),"rb");there=f!=nullptr;
    if(!f)return out;
    uint8_t piece[4096];for(std::size_t n;(n=std::fread(piece,1,sizeof piece,f))>0;)out.insert(out.end(),piece,piece+n);
    std::fclose(f);return out;
}
bool spill(const std::string& path,const uint8_t* bytes,std::size_t count) {
    std::FILE* f=std::fopen(path.c_str(),"wb");if(!f)return false;
    const bool ok=std::fwrite(bytes,1,count,f)==count;return std::fclose(f)==0 && ok;
}
// r then s, 32 bytes each, as two integers in a sequence: what openssl reads.
std::vector<uint8_t> der(const uint8_t raw[64]) {
    const auto integer=[](const uint8_t* v){
        std::size_t from=0;while(from<31 && !v[from])++from;
        std::vector<uint8_t> out{0x02,0};
        if(v[from]&0x80)out.push_back(0);
        out.insert(out.end(),v+from,v+32);out[1]=static_cast<uint8_t>(out.size()-2);return out;
    };
    const auto r=integer(raw),s=integer(raw+32);
    std::vector<uint8_t> out{0x30,static_cast<uint8_t>(r.size()+s.size())};
    out.insert(out.end(),r.begin(),r.end());out.insert(out.end(),s.begin(),s.end());return out;
}
}
int main(int count,char** args) {
    if(count!=5)return 2;
    const std::string descriptionPath=args[1],imagePath=args[2],work=args[4];
    const uint32_t slot=static_cast<uint32_t>(std::strtoul(args[3],nullptr,10));
    const uint8_t* key=lookout::boardUpdateKey;
    Image image;
    const Why why=examine(boardManager43,slot,keySet(key),
        [&](char* text,std::size_t room)->int {
            bool there=false;const auto bytes=slurp(descriptionPath,there);
            if(!there)return -1;
            const std::size_t n=bytes.size()<room?bytes.size():room;
            std::memcpy(text,bytes.data(),n);return static_cast<int>(n);
        },
        [&](const Image& described) {
            uint8_t message[signedSize];signedBytes(described,message);
            // The fixed opening of a P-256 public key, then the header's point.
            std::vector<uint8_t> spki{0x30,0x59,0x30,0x13,0x06,0x07,0x2a,0x86,0x48,0xce,0x3d,0x02,0x01,0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07,0x03,0x42,0x00};
            spki.insert(spki.end(),key,key+65);
            const auto signature=der(described.signature);
            if(!spill(work+"/public.der",spki.data(),spki.size()) || !spill(work+"/message",message,sizeof message) || !spill(work+"/signature",signature.data(),signature.size()))return false;
            const std::string command="openssl dgst -sha256 -verify '"+work+"/public.der' -keyform DER -signature '"+work+"/signature' '"+work+"/message' >/dev/null 2>&1";
            return std::system(command.c_str())==0;
        },
        [&](uint32_t most,uint32_t& bytes,uint8_t digest[32]) {
            bool there=false;auto held=slurp(imagePath,there);
            if(!there)return false;
            if(held.size()>most)held.resize(most);             // As the board reads: one byte more than it says, at most.
            if(!spill(work+"/read",held.data(),held.size()))return false;
            const std::string command="openssl dgst -sha256 -binary '"+work+"/read' > '"+work+"/digest'";
            if(std::system(command.c_str())!=0)return false;
            const auto made=slurp(work+"/digest",there);
            if(made.size()!=32)return false;
            std::memcpy(digest,made.data(),32);bytes=static_cast<uint32_t>(held.size());
            return true;
        },image);
    std::printf("why=%u key=%d\n",static_cast<unsigned>(why),keySet(key));
    return 0;
}
