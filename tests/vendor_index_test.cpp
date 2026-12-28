#include "vendor_index.h"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

int main(int argc,char** argv) {
    assert(argc==2);
    std::ifstream file(argv[1],std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file),{}};
    using namespace lookout::vendor;
    uint8_t address[]={0x04,0,0,0xab,0xc1,1};
    auto read=[&](uint32_t off,void* out,size_t n) {
        if(off>bytes.size() || n>bytes.size()-off)return false;
        std::memcpy(out,bytes.data()+off,n);return true;
    };
    auto name=[&] {return std::string(lookup(key(address),bytes.size(),read).name);};
    assert(name()=="Narrow");
    address[4]=0xd0;assert(name()=="Middle");
    address[3]=0xb0;assert(name()=="Broad");
    address[2]=1;assert(name().empty());
    assert(key(address,true)==0);
    address[0]=2;assert(!key(address));address[0]=1;assert(!key(address));
    address[0]=4;address[2]=0;
    assert(!lookup(key(address),bytes.size()-1,read).name[0]);
    assert(!lookup(key(address),bytes.size(),[](uint32_t,void*,size_t){return false;}).name[0]);
    std::fill(bytes.begin()+8+6,bytes.begin()+8+46,'x');
    assert(name().empty());
    bytes[0]=0;assert(name().empty());
    Detail detail;
    detail.cached.key=key(address);std::strcpy(detail.cached.name,"Saved");
    assert(!std::strcmp(detail.label(address),"Saved"));
    address[3]++;assert(!std::strcmp(detail.label(address),"UNKNOWN"));
    assert(!std::strcmp(detail.label(address,true),"UNKNOWN") && !detail.wanted);
    {   // Names for a list's rows: one key wanted at a time, the first not held.
        Names<2> names;
        names.begin();assert(!names.name(0,0) && !names.wanted());                 // A made-up address has no key.
        assert(!names.name(10,0) && !names.name(11,0) && names.wanted()==10);
        assert(!names.result({10,""},0));                                           // The fetch has started: not an answer.
        assert(names.result({10,"Maker Ten"},0));
        names.begin();assert(!std::strcmp(names.name(10,1),"Maker Ten") && !names.name(11,1) && names.wanted()==11);
        // The card has no name for it: held as none, and asked again later.
        assert(!names.result({11,""},1) && names.result({11,""},1));
        names.begin();assert(!names.name(11,2) && !names.wanted());
        names.begin();assert(!names.name(11,1+Names<2>::retryAfter) && names.wanted()==11);
        assert(!names.result({11,""},40) && names.result({11,"Maker Eleven"},40));
        // A third name takes the oldest place; the one put out is wanted again when asked for.
        names.begin();assert(!names.name(12,41) && names.wanted()==12);
        assert(!names.result({12,""},41) && names.result({12,"Maker Twelve"},41));
        names.begin();assert(!names.name(10,42) && names.wanted()==10 && !std::strcmp(names.name(11,42),"Maker Eleven") && !std::strcmp(names.name(12,42),"Maker Twelve"));
        // Not asking: what is held is given, and nothing becomes wanted.
        names.begin();assert(!names.name(10,42,false) && !names.wanted() && !std::strcmp(names.name(11,42,false),"Maker Eleven"));
        // An answer that never comes: given up, so the next row gets its turn.
        assert(!names.result({10,""},42));
        names.begin();assert(!names.name(10,43) && names.wanted()==10);
        names.begin();assert(!names.name(10,42+Names<2>::giveUpAfter) && !names.wanted());
    }
}
