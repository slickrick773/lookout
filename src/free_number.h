#pragma once
// Which numbers a log's files have taken in its folder, from the folder's names read once.
//
// A log's file is <stem>_NNN.<extension>, and a new one takes the first number that is free.
// Asking the card whether each name exists, one after another, searched the folder afresh for
// every one: with some hundreds of files that was seconds for each writer, with the bus held
// that the display shares, and the pages stood still (measured 2026-12-08, a write to the
// display waited 12.8 s). One pass over the folder's names tells the same thing.
#include <bitset>
#include <cstddef>
#include <cstring>
#include <strings.h>

namespace lookout {

template<std::size_t Most> class FreeNumbers {
public:
    FreeNumbers(const char* stem,const char* extension) : stem_(stem),extension_(extension),stemLength_(std::strlen(stem)) {}
    // One name from the folder. A card's names compare without regard to case.
    void saw(const char* name) {
        ++seen_;
        if(!name || strncasecmp(name,stem_,stemLength_) || name[stemLength_]!='_')return;
        const char* digits=name+stemLength_+1;
        std::size_t number=0;int count=0;
        for(;digits[count]>='0' && digits[count]<='9';++count)number=number*10+static_cast<std::size_t>(digits[count]-'0');
        if(count!=3 || digits[3]!='.' || strcasecmp(digits+4,extension_) || number>=Most)return;
        taken_.set(number);
    }
    // The first number free at or after `from`, or -1 when every one is taken.
    int first(int from=0) const {
        for(std::size_t n=from<0?0:static_cast<std::size_t>(from);n<Most;++n)if(!taken_.test(n))return static_cast<int>(n);
        return -1;
    }
    unsigned seen() const {return seen_;}                                   // Names in the folder, whosever they are.
    unsigned taken() const {return static_cast<unsigned>(taken_.count());}  // Of them, this log's.
private:
    const char* stem_;const char* extension_;std::size_t stemLength_;
    std::bitset<Most> taken_{};unsigned seen_=0;
};

}
