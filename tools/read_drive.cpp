// What a saved drive came to, as the handheld's SAVED DRIVE page says it, read on a computer from
// the drive's folder by the same code (src/drive_summary.h). Counts only: no name, address or place.
//   make read-drive && build/read-drive "CARD/Lookout/Drives/Drive 011"
#include "drive_summary.h"
#include "../firmware/ws_c5_35/src/watchlist_data.h"
#include "ble_watchlist.h"
#include "name_watchlist.h"
#include <string>
#include <vector>
int main(int argc,char** argv) {
    if(argc<2){std::fprintf(stderr,"usage: read-drive DRIVE_FOLDER...\n");return 2;}
    std::vector<uint32_t> room(lookout::drives::Distinct::slots);
    lookout::drives::Distinct things(room.data(),room.size());
    static lookout::drives::Reader reader(things);
    // The way driven and what on the shipped alert list was heard, as the TRACK page has them.
    skateboard::core::Watchlist list;
    list.entries=lookout::watchdata::entries;list.count=sizeof lookout::watchdata::entries/sizeof *lookout::watchdata::entries;
    list.ble=lookout::bleWatchShippedEntries;list.bleCount=lookout::bleWatchShipped;list.names=lookout::nameWatchShippedEntries;list.nameCount=lookout::nameWatchShipped;
    static lookout::drives::Route route;reader.route(&route,&list);
    static char piece[16384];
    for(int i=1;i<argc;++i) {
        const std::string folder=argv[i];unsigned files=0;
        reader.clear();
        for(const bool track:{false,true})if(FILE* f=std::fopen((folder+(track?"/Track.gpx":"/Sightings.csv")).c_str(),"rb")) {
            for(std::size_t n;(n=std::fread(piece,1,sizeof piece,f));)if(track)reader.track(piece,n);else reader.sightings(piece,n);
            reader.fileDone();std::fclose(f);++files;
        }
        const auto s=reader.summary();
        std::printf("read: files %u, started %s UTC, %u s, %u m, networks %u%s, devices %u, rows %u, points %u, lines passed over %u\n",files,s.started[0]?s.started:"?",
                    unsigned(s.seconds),unsigned(s.metres),unsigned(s.networks),s.atLeast?" at least":"",unsigned(s.devices),unsigned(reader.rows()),unsigned(reader.points()),unsigned(reader.strange()));
        unsigned gaps=0,alerts=0;
        for(std::size_t k=0;k<route.pointCount;++k)gaps+=route.points[k].gap;
        for(std::size_t k=0;k<route.markCount;++k)alerts+=list.tier(route.marks[k].watch)==skateboard::core::watchAlert;
        std::printf("track page: points kept %u, stretches not known %u, matches %u%s (%u of them alerts)\n",unsigned(route.pointCount),gaps,unsigned(route.markCount),route.more?" or more":"",alerts);
        if(FILE* f=std::fopen((folder+"/Summary.csv").c_str(),"rb")) {
            const std::size_t n=std::fread(piece,1,sizeof piece,f);std::fclose(f);
            lookout::drives::Summary own;
            if(!own.parse(piece,n)){std::puts("recorded: Summary.csv is not whole");continue;}
            std::printf("recorded: started %s UTC, %u s, %u m, networks %u, devices %u, alerts %u, card errors %u, restarts %u, rows lost %u\n",own.started,
                        unsigned(own.seconds),unsigned(own.metres),unsigned(own.networks),unsigned(own.devices),unsigned(own.alerts),unsigned(own.cardErrors),unsigned(own.cardRestarts),unsigned(own.rowsLost));
        }
    }
}
