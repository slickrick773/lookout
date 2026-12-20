// The first free number of a log, from its folder's names. Made-up names only.
#include "free_number.h"
#include <cassert>
#include <cstdio>

int main() {
    using Numbers=lookout::FreeNumbers<1000>;
    {   // An empty folder: nought.
        Numbers n("lookout_nodes","csv");assert(n.first()==0 && n.seen()==0 && n.taken()==0);
    }
    {   // The first gap is taken, as asking for each name in turn would find it.
        Numbers n("lookout_nodes","csv");
        for(const char* name:{"lookout_nodes_000.csv","lookout_nodes_001.csv","lookout_nodes_003.csv"})n.saw(name);
        assert(n.first()==2 && n.first(3)==4 && n.first(-1)==2 && n.taken()==3 && n.seen()==3);
    }
    {   // Another log's files, another extension, a longer stem and odd names are not this log's.
        Numbers n("lookout_nodes","csv");
        for(const char* name:{"lookout_node_channels_000.csv","lookout_nodes_000.txt","lookout_nodes_0000.csv","lookout_nodes_00.csv",
                              "lookout_nodes_abc.csv","lookout_nodes.csv","lookout_nodes_000.csv.bak","other_000.csv",".","..",""})n.saw(name);
        n.saw(nullptr);
        assert(n.first()==0 && n.taken()==0 && n.seen()==12);
    }
    {   // A card's names compare without regard to case.
        Numbers n("lookout_nodes","csv");n.saw("LOOKOUT_NODES_000.CSV");assert(n.first()==1);
    }
    {   // In any order, and with every number taken there is none.
        Numbers n("s","e");char name[16];
        for(int i=999;i>=0;--i){std::snprintf(name,sizeof name,"s_%03d.e",i);n.saw(name);}
        assert(n.first()==-1 && n.taken()==1000);
        lookout::FreeNumbers<10> small("s","e");small.saw("s_010.e");small.saw("s_009.e");assert(small.taken()==1 && small.first(9)==-1 && small.first()==0);
    }
    std::puts("free number: the first gap, other logs' names left alone, any order, case, and a full folder");
    return 0;
}
