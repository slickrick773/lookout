#pragma once
#include "skateboard/catalog.h"
#include <array>
namespace skateboard {
struct Route {
    ScreenId screen = 0;
    ItemId item = 0;
    std::size_t first = 0;
    ItemId selected = 0;
    int scrollOffset = -1; // Optional pixel viewport; negative retains paged semantics.
};
// Navigation stores presentation state, not records or product commands. The
// caller validates routes against its catalog. Input must outlive this object.
template <std::size_t Capacity = 4> class Navigation {
public:
    explicit Navigation(Input& input) : input_(input) {}
    Navigation(const Navigation&)=delete;
    Navigation& operator=(const Navigation&)=delete;
    bool root(Route route) {
        if (!route.screen || Capacity==0)return false;
        routes_[0]=route;count_=1;input_.reset();return true;
    }
    bool canPush() const {return count_>0 && count_<Capacity;}
    bool push(Route route) {
        if(!route.screen || !canPush())return false;
        routes_[count_++]=route;input_.reset();return true;
    }
    bool replace(Route route) {
        if(!route.screen || !count_)return false;
        routes_[count_-1]=route;input_.reset();return true;
    }
    bool back() {
        if(count_<2)return false;
        --count_;input_.reset();return true;
    }
    const Route* at(std::size_t i) const {return i<count_?&routes_[i]:nullptr;}
    const Route* current() const {return count_?&routes_[count_-1]:nullptr;}
    const Route* previous() const {return count_>1?&routes_[count_-2]:nullptr;}
    std::size_t depth() const {return count_;}
private:
    Input& input_;
    std::array<Route,Capacity> routes_{};
    std::size_t count_=0;
};
}
