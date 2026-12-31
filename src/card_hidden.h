#pragma once
// What FILES does not list, on every board that has the page: files that are the board's own to keep, where one tap
// would lose the keys to the upload services or the list of what each service has had. One rule, so that two boards
// cannot come to differ. And the marks that go with a recording when it is deleted, since no page shows them.
#include "files_app.h"
#include <cstring>
#include <strings.h>
namespace lookout::cardfiles {
// `name`: a file's name with no folder. In any folder, and whatever the capitals: a card's names have none that count.
inline bool hidden(const char* name) {
    for(const char* each:{"lookout_upload.cfg","lookout_upload.tmp","lookout_upload.old",   // The keys, and what a change to them leaves while it is made.
                          "lookout_watch.txt"})                                             // The owner's own watch names.
        if(!strcasecmp(name,each))return true;
    const std::size_t n=std::strlen(name);
    return n>4 && !strcasecmp(name+n-4,".upl");                // What each service has had of a recording.
}
// A deleted file's path made its marks' path, in place. False, and the path left alone, when it is no recording.
inline bool marksOf(char* path) {
    const char* slash=std::strrchr(path,'/');const char* leaf=slash?slash+1:path;
    const std::size_t n=std::strlen(leaf);
    if(n<=4 || std::strcmp(leaf+n-4,".csv") || !(!std::strcmp(leaf,"Sightings.csv") || FilesApp::isDriveFile(leaf)))return false;
    std::strcpy(path+std::strlen(path)-4,".upl");
    return true;
}
}
