#pragma once
#include "skateboard/core.h"
#include <array>
#include <cstring>
namespace skateboard {
struct ThemeEntry {const char* id; const char* label; const Theme* theme;};
// No bundled list in core. Application registers themes after validation.
// Entries copied; strings/theme objects remain caller-owned and immutable.
template <std::size_t Capacity = 16> class ThemeRegistry {
public:
    bool add(ThemeEntry e) {
        if (!e.id || !e.id[0] || !e.label || !e.label[0] || !e.theme ||
            count_==Capacity || find(e.id) || !validateTheme(*e.theme)) return false;
        entries_[count_++]=e; return true;
    }
    const ThemeEntry* find(const char* id) const {
        if (!id) return nullptr;
        for(std::size_t i=0;i<count_;++i) if(std::strcmp(entries_[i].id,id)==0)return &entries_[i];
        return nullptr;
    }
    const ThemeEntry* at(std::size_t i) const {return i<count_ ? &entries_[i] : nullptr;}
    std::size_t size() const {return count_;}
private:
    std::array<ThemeEntry,Capacity> entries_{};
    std::size_t count_=0;
};
}
