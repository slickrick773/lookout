// When a board's settings are written to its store (src/manager_keep.h).
#include "manager_keep.h"
#include <cassert>
#include <cstdio>
using lookout::manager::Keeper;
int main() {
    {   // Nothing changed since the store was read: nothing written.
        Keeper k;k.loaded(7);
        assert(!k.due(7,0) && !k.due(7,60000) && k.writes()==0);
    }
    {   // A change is written two seconds after the last one, once.
        Keeper k;k.loaded(7);
        assert(!k.due(8,1000) && !k.due(8,2999));
        assert(!k.due(9,2999) && !k.due(9,4998));                  // Changed again: the two seconds start again.
        assert(k.due(9,4999));k.wrote(true,9,4999);
        assert(!k.due(9,5000) && !k.due(9,60000) && k.writes()==1 && k.refused()==0);
        assert(!k.due(10,60000) && k.due(10,62000));
    }
    {   // A write refused is not called saved, and is tried again ten seconds on.
        Keeper k;k.loaded(1);
        assert(!k.due(2,0) && k.due(2,2000));k.wrote(false,2,2000);
        assert(!k.due(2,2001) && !k.due(2,11999) && k.due(2,12000) && k.refused()==1);
        k.wrote(false,2,12000);assert(!k.due(2,21999) && k.due(2,22000));
        k.wrote(true,2,22000);assert(!k.due(2,40000) && k.writes()==1 && k.refused()==2);
    }
    {   // The clock going round does not hold a write back.
        Keeper k;k.loaded(1);
        assert(!k.due(2,0xFFFFFF00u) && k.due(2,0x000007D0u-0x100u));
    }
    std::puts("manager keep: pass");
    return 0;
}
