#pragma once
// A manager's card, laid out as a handheld's (src/card_folders.h), so that FILES shows it with the handheld's
// own pages and a computer's tools read it as they read a handheld's card:
//   Lookout/Drives/Drive NNN/Sightings.csv   the rows of one recording
//   Lookout/Drives/Drive NNN/Track.gpx       where it went (manager_track.h)
//   Lookout/Drives/Drive NNN/Summary.csv     what it came to (manager_tally.h)
//   Lookout/Logs/Alerts/skateboard_matches_NNN.csv   the match log
//   Lookout/Logs/Clients/lookout_clients_NNN.csv     clients and probes
// A card's names compare without regard to case, so the folder this board made as `lookout` before it had
// folders is the same one: what it wrote there (rec_, alerts_ and clients_ files) stays where it is, is
// listed with the rest, and is not moved or renamed.
//
// And the card's part of FILES: a folder's list, one file deleted, the old logs deleted. The page speaks
// in the handheld's paths ("/Lookout/Drives"); `root` is where the card is ("/card" on the board, a folder at
// the desk). What the page may reach is the Lookout folder and the files at the card's top: the card's other
// folders (the map's) are not listed and nothing in them is deleted from here.
//
// Each name in a folder is asked of the card in turn for its size and its date, which a handheld reads with
// the name. With some hundreds of names in one folder that is slow, and the card's one task does nothing else
// meanwhile: not measured on a board.
// No clock and no radio. One caller: the card's task.
#include "card_folders.h"
#include "card_hidden.h"
#include "files_app.h"
#include "free_number.h"
#include "old_logs.h"
#include "saved_card.h"
#include <bitset>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <iterator>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
namespace lookout::manager::cardfiles {
inline constexpr std::size_t pathRoom=192;
inline constexpr char alerts[]="/Lookout/Logs/Alerts",clients[]="/Lookout/Logs/Clients";
inline constexpr char alertsStem[]="skateboard_matches",clientsStem[]="lookout_clients";
inline constexpr int mostNumbers=1000;

// A page's path with nothing in it that leads elsewhere: empty or from a slash, no empty part, no dot part.
inline bool clean(const char* path) {
    if(!path[0] || !std::strcmp(path,"/"))return true;
    if(path[0]!='/')return false;
    for(const char* part=path+1;;) {
        const char* end=std::strchr(part,'/');
        const std::size_t length=end?static_cast<std::size_t>(end-part):std::strlen(part);
        if(!length)return false;                               // Two slashes together, or one at the end.
        if(part[0]=='.' && (length==1 || (length==2 && part[1]=='.')))return false;
        if(!end)return true;
        part=end+1;
    }
}
inline bool top(const char* path) {return !path[0] || !std::strcmp(path,"/");}
// In the Lookout folder, or the folder itself.
inline bool inLookout(const char* path) {
    const std::size_t n=sizeof folders::home-1;
    return clean(path) && !strncasecmp(path,folders::home,n) && (!path[n] || path[n]=='/');
}
// A file at the card's top: "/name".
inline bool topFile(const char* path) {return clean(path) && path[0]=='/' && path[1] && !std::strchr(path+1,'/');}
inline bool onCard(char* out,std::size_t room,const char* root,const char* path) {
    const int n=std::snprintf(out,room,"%s%s",root,top(path)?"":path);
    return n>0 && static_cast<std::size_t>(n)<room;
}
inline bool isFolder(const char* cardPath) {struct stat facts{};return stat(cardPath,&facts)==0 && S_ISDIR(facts.st_mode);}
// The folders this board writes in, made when they are not there. False when one could not be.
inline bool makeFolders(const char* root) {
    for(const char* each:{folders::home,folders::drives,folders::logs,static_cast<const char*>(alerts),static_cast<const char*>(clients)}) {
        char path[pathRoom];
        if(!onCard(path,sizeof path,root,each))return false;
        if(mkdir(path,0777)!=0 && !isFolder(path))return false;
    }
    return true;
}
inline bool drivePath(char* out,std::size_t room,const char* root,int number,const char* leaf) {
    const int n=std::snprintf(out,room,"%s%s/Drive %03d%s%s",root,folders::drives,number,leaf[0]?"/":"",leaf);
    return n>0 && static_cast<std::size_t>(n)<room;
}
// How long a drive's rows are on the card that is in, as SavedCard asks (saved_card.h): no such file, and no answer, told apart.
inline std::int64_t rowsLength(const char* root,int number) {
    char name[pathRoom];struct stat is{};
    if(!drivePath(name,sizeof name,root,number,"Sightings.csv"))return SavedCard::notThere;
    errno=0;
    return !stat(name,&is)?static_cast<std::int64_t>(is.st_size):errno==ENOENT || errno==ENOTDIR?SavedCard::notThere:SavedCard::notKnown;
}
// The same file as the page names it, for asking whether it is being written.
inline bool drivePage(char* out,std::size_t room,int number,const char* leaf) {return drivePath(out,room,"",number,leaf);}
inline bool logPage(char* out,std::size_t room,const char* folder,const char* stem,int number) {
    const int n=std::snprintf(out,room,"%s/%s_%03d.csv",folder,stem,number);
    return n>0 && static_cast<std::size_t>(n)<room;
}
// A folder for a new drive: the first number no drive has, as the handheld takes it, the folder made. -1 when
// there is none to be had.
inline int newDrive(const char* root) {
    if(!makeFolders(root))return -1;
    char path[pathRoom];
    if(!onCard(path,sizeof path,root,folders::drives))return -1;
    std::bitset<mostNumbers> taken;
    DIR* folder=opendir(path);
    if(!folder)return -1;
    for(struct dirent* entry;(entry=readdir(folder));){const int n=folders::driveNumber(entry->d_name);if(n>=0 && n<mostNumbers)taken.set(static_cast<std::size_t>(n));}
    closedir(folder);
    for(int n=0;n<mostNumbers;++n) {
        if(taken.test(static_cast<std::size_t>(n)))continue;
        if(drivePath(path,sizeof path,root,n,"") && mkdir(path,0777)==0)return n;
        if(!isFolder(path))return -1;                          // Not there and not to be made: the card's trouble, not a name taken.
    }
    return -1;
}
// The first number a log's files have not taken in its folder, or -1.
inline int newLog(const char* root,const char* folderPage,const char* stem) {
    if(!makeFolders(root))return -1;
    char path[pathRoom];
    if(!onCard(path,sizeof path,root,folderPage))return -1;
    FreeNumbers<mostNumbers> numbers(stem,"csv");
    DIR* folder=opendir(path);
    if(!folder)return -1;
    for(struct dirent* entry;(entry=readdir(folder));)numbers.saw(entry->d_name);
    closedir(folder);
    return numbers.first();
}

struct Listed {std::size_t count=0,total=0;uint32_t kilobytes=0;bool read=false;};
// A folder's list for the page: the newest `FilesApp::most` of what the page's question takes, newest first,
// how many there are and their size together. `openNow(page path)` says whether this board is writing a file.
// `read` false: the card would not be read.
template<class OpenNow> Listed list(const char* root,const FilesApp::Listing& query,FilesApp::Entry* out,OpenNow openNow) {
    Listed found;uint64_t bytes=0;
    if(query.focused()){found.read=true;return found;}         // A handheld's recordings from before its folders: a board has none.
    const bool above=top(query.folder);
    if(!above && !inLookout(query.folder)){found.read=true;return found;}
    const auto collect=[&](const FilesApp::Entry& e) {
        if(!query.accepts(e))return;
        ++found.total;bytes+=e.bytes;
        FilesApp::keepNewest(out,found.count,e);
    };
    const bool home=!std::strcmp(query.folder,folders::home),drives=!std::strcmp(query.folder,folders::drives);
    if((home || drives) && !makeFolders(root))return found;
    if(home){FilesApp::Entry up{};std::snprintf(up.name,sizeof up.name,"SD root");up.directory=true;collect(up);}   // The handheld's own way up.
    char path[pathRoom];
    if(!onCard(path,sizeof path,root,query.folder))return found;
    DIR* folder=opendir(path);
    if(!folder){struct stat facts{};found.read=!above && stat(path,&facts)!=0 && errno==ENOENT;return found;}   // A folder not made yet is an empty one.
    const bool withFolders=query.folder[0] || !query.drives;
    for(struct dirent* entry;(entry=readdir(folder));) {
        const char* name=entry->d_name;
        if(name[0]=='.' || std::strlen(name)>=sizeof out[0].name || lookout::cardfiles::hidden(name))continue;
        char file[pathRoom+40];struct stat facts{};
        if(std::snprintf(file,sizeof file,"%s/%s",path,name)>=static_cast<int>(sizeof file) || stat(file,&facts)!=0)continue;
        FilesApp::Entry e{};
        e.directory=S_ISDIR(facts.st_mode);
        if(e.directory && (!withFolders || (above && strcasecmp(name,"Lookout"))))continue;
        std::snprintf(e.name,sizeof e.name,"%s",above && e.directory?"Lookout":name);
        e.bytes=e.directory?0:static_cast<uint32_t>(facts.st_size);e.modified=FilesApp::cardTime(facts.st_mtime);
        char page[pathRoom];
        e.open=!e.directory && folders::join(page,sizeof page,above?"/":query.folder,e.name) && openNow(static_cast<const char*>(page));
        collect(e);
    }
    closedir(folder);
    found.kilobytes=static_cast<uint32_t>(bytes/1000);found.read=true;
    return found;
}
// One file deleted, by the page's path: in the Lookout folder or at the card's top, and not being written. A recording's
// marks go with it, as on the handheld.
template<class OpenNow> bool removeFile(const char* root,const char* page,OpenNow openNow) {
    char path[pathRoom];struct stat facts{};
    if(!page[0] || !(inLookout(page) || topFile(page)) || openNow(page) || !onCard(path,sizeof path,root,page))return false;
    if(stat(path,&facts)!=0 || !S_ISREG(facts.st_mode) || unlink(path)!=0)return false;
    if(lookout::cardfiles::marksOf(path))unlink(path);
    return true;
}
// This board's own log from before it had folders, in the Lookout folder: alerts_NNNN.csv or clients_NNNN.csv and no other
// name, as a file of the owner's may well begin with such a word.
inline bool earlyLog(const char* name) {
    const char* rest=!strncasecmp(name,"alerts_",7)?name+7:!strncasecmp(name,"clients_",8)?name+8:nullptr;
    if(!rest)return false;
    for(int i=0;i<4;++i)if(rest[i]<'0' || rest[i]>'9')return false;
    return !strcasecmp(rest+4,".csv");
}
// Every old log not being written: what the handheld clears, by the same list (src/old_logs.h), and the match logs and the
// clients files from before this board had folders. A few files a step, as the task that deletes is the one that writes a
// drive, and the nodes' frames wait for it meanwhile. The names first and then the deleting: a folder is not changed while
// it is read.
class Purge {
public:
    static constexpr std::size_t most=4;
    void begin() {at_=0;gone_=0;}
    unsigned gone() const {return gone_;}                     // How many went.
    // True once there is nothing left to do.
    template<class OpenNow> bool step(const char* root,OpenNow openNow) {
        static constexpr std::size_t shared=std::size(oldlogs::folders);
        if(at_>shared)return true;
        const bool early=at_==shared;const char* from=early?folders::home:oldlogs::folders[at_];
        char path[pathRoom],names[most][32];std::size_t held=0;unsigned removed=0;
        DIR* folder=onCard(path,sizeof path,root,from)?opendir(path):nullptr;
        if(folder) {
            for(struct dirent* entry;held<most && (entry=readdir(folder));) {
                char page[pathRoom];const char* name=entry->d_name;
                if(!(early?earlyLog(name):oldlogs::named(name)) || std::strlen(name)>=sizeof names[0])continue;
                if(folders::join(page,sizeof page,from,name) && !openNow(static_cast<const char*>(page)))std::snprintf(names[held++],sizeof names[0],"%s",name);
            }
            closedir(folder);
        }
        for(std::size_t i=0;i<held;++i){char page[pathRoom];if(folders::join(page,sizeof page,from,names[i]) && removeFile(root,page,openNow))++removed;}
        gone_+=removed;
        if(!removed || held<most)++at_;                       // None would go, or that was the last of them: the next folder.
        return at_>shared;
    }
private:
    std::size_t at_=0;unsigned gone_=0;
};
// All of it at once.
template<class OpenNow> unsigned purge(const char* root,OpenNow openNow) {
    Purge all;
    while(!all.step(root,openNow)){}
    return all.gone();
}
}
