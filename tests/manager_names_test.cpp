// Makers' names held whole in memory (src/manager_names.h), against a made-up file in the handhelds' format.
#include "manager_names.h"
#include <cassert>
#include <cstdio>
#include <vector>
using lookout::manager::Names;
namespace vendor=lookout::vendor;
// One record: how many bits, the prefix in five bytes, a name of up to 39 characters.
static void record(std::vector<uint8_t>& file,uint8_t bits,uint64_t prefix,const char* name) {
    uint8_t r[46]{};r[0]=bits;
    const uint64_t shifted=prefix<<(40-bits);
    for(unsigned i=0;i<5;++i)r[5-i]=static_cast<uint8_t>(shifted>>(8*i));
    std::snprintf(reinterpret_cast<char*>(r+6),40,"%s",name);
    file.insert(file.end(),r,r+sizeof r);
}
int main() {
    // Two made-up makers, in the file's order (by bits, then prefix): locally administered addresses are never
    // looked up, so these are plain ones nobody was assigned in this test's world.
    std::vector<uint8_t> file{'L','O','V','1',2,0,0,0};
    record(file,24,0x00AA01,"MADE UP ONE");
    record(file,28,0x00AA020,"MADE UP TWO");
    const uint8_t one[6]={0x00,0xAA,0x01,0x10,0x20,0x30},two[6]={0x00,0xAA,0x02,0x0F,0x20,0x30},other[6]={0x00,0xAA,0x03,1,2,3};
    Names names;vendor::Result empty,found;
    // Nothing held: asked once, answered empty.
    assert(!names.held() && names.step(vendor::key(one),empty,found) && empty.key==vendor::key(one) && !empty.name[0] && !found.name[0]);
    assert(!names.step(vendor::key(one),empty,found));
    // The file held: the same key is asked again, and named.
    names.hold(file.data(),file.size());
    assert(names.held() && names.step(vendor::key(one),empty,found) && !empty.name[0] && !std::strcmp(found.name,"MADE UP ONE") && found.key==vendor::key(one));
    assert(!names.step(vendor::key(one),empty,found));
    assert(names.step(vendor::key(two),empty,found) && !std::strcmp(found.name,"MADE UP TWO"));
    assert(names.step(vendor::key(other),empty,found) && !found.name[0]);
    // No key wanted, then the first again: asked anew.
    assert(!names.step(0,empty,found) && names.step(vendor::key(one),empty,found) && found.name[0]);
    assert(names.lookups()==5 && names.named()==3);
    // A file cut short is no file: nothing is named, and nothing is read past its end.
    names.hold(file.data(),file.size()-1);
    assert(names.step(vendor::key(two),empty,found) && !found.name[0]);
    names.hold(nullptr,100);
    assert(!names.held() && !names.find(vendor::key(one)).name[0]);
    std::puts("manager names: pass");
    return 0;
}
