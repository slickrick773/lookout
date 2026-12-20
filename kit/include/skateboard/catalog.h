#pragma once
#include "skateboard/core.h"
#include <array>
#include <cstring>
namespace skateboard {
using ScreenId = uint32_t;
struct ScreenEntry {
    ScreenId id;
    const char* label;
    const Screen* screen;
    Capabilities required = 0;
    bool hideWhenMissing = false;
    Availability state(Capabilities supplied, bool enabled = true) const {
        return availability(supplied,required,enabled,hideWhenMissing);
    }
};
// Entries are copied; strings/screens are borrowed and must outlive the catalog.
// IDs belong to the application. Capacity is explicit and allocates no heap.
template <std::size_t Capacity = 16> class ScreenCatalog {
public:
    bool add(ScreenEntry entry) {
        if (!entry.id || !entry.label || !entry.label[0] || !entry.screen ||
            count_ == Capacity || find(entry.id)) return false;
        entries_[count_++]=entry; return true;
    }
    const ScreenEntry* find(ScreenId id) const {
        for (std::size_t i=0;i<count_;++i) if(entries_[i].id==id)return &entries_[i];
        return nullptr;
    }
    const ScreenEntry* at(std::size_t i) const {return i<count_ ? &entries_[i] : nullptr;}
    const Screen* resolve(ScreenId id, Capabilities supplied, bool enabled = true) const {
        const auto* e=find(id);
        return e && e->state(supplied,enabled)==Availability::Available ? e->screen : nullptr;
    }
    std::size_t size() const {return count_;}
private:
    std::array<ScreenEntry,Capacity> entries_{};
    std::size_t count_=0;
};
}
