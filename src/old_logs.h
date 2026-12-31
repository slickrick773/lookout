#pragma once
// What DELETE OLD LOGS takes, on every board that has the button: which folders are looked in, and which files there are
// logs by their names. One list, so that two boards cannot come to differ. Never a recording, a track, a capture, a map
// or a file of the owner's: none of those has such a name. The board leaves out besides whatever it is writing now.
//
// The card's top is where logs were kept before there were folders. Captures are kept: their folder is the one of the log
// folders not looked in, and their names are not here.
#include <cstring>
namespace lookout::oldlogs {
inline constexpr const char* folders[]={"/","/Lookout/Logs/Alerts","/Lookout/Logs/Scan journals","/Lookout/Logs/Coverage","/Lookout/Logs/Nodes","/Lookout/Logs/Clients","/Lookout/Logs/Channels"};
inline bool named(const char* name) {
    for(const char* each:{"skateboard_matches_","lookout_journal_","lookout_coverage_","lookout_nodes_","lookout_clients_","lookout_channels_"})if(!std::strncmp(name,each,std::strlen(each)))return true;
    return false;
}
}
