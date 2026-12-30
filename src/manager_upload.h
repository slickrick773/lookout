#pragma once
// A drive sent to the services from the 4.3" board, as a handheld sends one: the handheld's run
// (firmware/ws_c5_35/src/upload_run.h) and its keys page's card work (upload_keys.h), with the card as a
// folder and the network behind an interface (Wire), so that all of it but the radio and the checked
// connection runs at the desk (tests/manager_upload_test.cpp). Which files are due, the marks, what a request
// looks like and what an answer means are still src/upload_plan.h's, and are not said again here.
//
//   the keys file   `lookout_upload.cfg` at the card's top, read whole or not at all, and changed through its
//                   temporary and old names as upload_plan.h's replaceKeys() has it: a card set up in a
//                   handheld works in this board, and one set up here works in a handheld
//   the recordings  `Lookout/Drives/Drive NNN/Sightings.csv`, and a handheld's from before its folders at the
//                   card's top, by the handheld's numbers (a drive's is its own and a thousand)
//   the marks       `Sightings.upl` beside each: a line added for each body a service took or refused for good
//   a run           the keys, what is due, the network joined, each drive to each service it is owed to in the
//                   handheld's order, the network left. A long one goes in pieces, a body each (upload_plan.h's
//                   Cuts). CANCEL, a recording begun or the network lost ends it after the body in hand; the
//                   network is left whichever way it ends
//
// WHERE IT DIFFERS FROM THE HANDHELD. A handheld restarts to send and restarts back, so what was asked and
// what came of it cross a restart there; this board stays up, and the run is told what was asked (Asked) and
// says what came of it in the same view. A recording with no row is known by reading it, not by the length of
// this board's own opening lines: a card may hold a handheld's drives beside this board's. And count() says
// how many drives SEND ALL would send, as its words on the handheld say it does.
//
// Nothing here prints. A run keeps counts (Tally) for the board's one line: no key, no network name and
// nothing of a recording is in them.
#include "card_folders.h"
#include "files_app.h"
#include "upload_plan.h"
#include "upload_settings_app.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
namespace lookout::manager::sending {
namespace up=lookout::upload;
using View=FilesApp::Uploads;
using KeysCard=UploadSettingsApp::Card;

inline constexpr std::size_t pathRoom=192,mostFound=512,ioBytes=16384,answerBytes=2048,bodyBytes=1024;
static_assert(ioBytes>=up::marksRoom);
// One block: the card's buffer, the packed file's, an answer, the answer's body.
inline constexpr std::size_t workBytes=2*ioBytes+answerBytes+bodyBytes;
inline constexpr char keysPath[]="/lookout_upload.cfg",keysTempPath[]="/lookout_upload.tmp",keysOldPath[]="/lookout_upload.old";
inline constexpr char packedPath[]="/lookout_send.tmp";     // A body packed for WiGLE, while it is on its way.
// The services in the order a run asks them.
inline constexpr up::Service order[]={up::Service::Wardrift,up::Service::Wigle,up::Service::WdgWars};

inline void wipe(void* at,std::size_t bytes) {volatile char* p=static_cast<volatile char*>(at);for(std::size_t i=0;i<bytes;++i)p[i]=0;}
// `root` is where the card is ("/card" on the board, a folder at the desk); `page` the path as a handheld names it.
inline bool onCard(char* out,std::size_t room,const char* root,const char* page) {
    const int n=std::snprintf(out,room,"%s%s",root,page);
    return n>0 && static_cast<std::size_t>(n)<room;
}
// A recording by the handheld's number, or the marks beside it.
inline bool recordingPath(char* out,std::size_t room,const char* root,unsigned number,bool marks) {
    char page[96];folders::recordingPath(page,sizeof page,static_cast<int>(number),false,marks);
    return onCard(out,room,root,page);
}

// ---- The keys file -----------------------------------------------------------------------------------
// The card, as the keys file's three names (upload_plan.h). A read is the whole file or nothing.
class KeysDisk {
public:
    using Kind=up::KeysFile;
    explicit KeysDisk(const char* root):root_(root) {}
    bool exists(Kind f) {const Slot* s=slot(f);return s && s->present;}
    bool rename(Kind from,Kind to) {
        Slot* a=slot(from);Slot* b=slot(to);char was[pathRoom],is[pathRoom];struct stat facts{};
        if(!a || !b || !path(was,sizeof was,*a) || !path(is,sizeof is,*b))return false;
        // A card will not rename onto a name that is taken. Nor does this, so the desk is as strict as the card.
        if(::stat(is,&facts)==0 || ::rename(was,is)!=0)return false;
        a->present=false;b->present=true;return true;
    }
    bool remove(Kind f) {
        Slot* s=slot(f);char name[pathRoom];
        if(!s || !path(name,sizeof name,*s) || ::unlink(name)!=0)return false;
        s->present=false;return true;
    }
    bool write(Kind f,const char* text,std::size_t bytes) {
        Slot* s=slot(f);char name[pathRoom];
        if(!s || !path(name,sizeof name,*s))return false;
        const int file=::open(name,O_WRONLY|O_CREAT|O_TRUNC,0666);
        if(file<0)return false;
        s->present=true;
        bool ok=true;
        for(std::size_t done=0;ok && done<bytes;){const ssize_t n=::write(file,text+done,bytes-done);if(n<=0)ok=false;else done+=static_cast<std::size_t>(n);}
        ok=::fsync(file)==0 && ok;
        return ::close(file)==0 && ok;
    }
    // How long the file is, or less than nought.
    long size(Kind f) {
        Slot* s=slot(f);char name[pathRoom];struct stat facts{};
        return s && path(name,sizeof name,*s) && ::stat(name,&facts)==0 && S_ISREG(facts.st_mode)?static_cast<long>(facts.st_size):-1;
    }
    int read(Kind f,char* out,std::size_t room) {
        Slot* s=slot(f);char name[pathRoom];
        const long size=this->size(f);
        if(size<0 || static_cast<std::size_t>(size)>room || !path(name,sizeof name,*s))return -1;
        const int file=::open(name,O_RDONLY);
        if(file<0)return -1;
        std::size_t have=0;
        while(have<static_cast<std::size_t>(size)){const ssize_t n=::read(file,out+have,static_cast<std::size_t>(size)-have);if(n<=0)break;have+=static_cast<std::size_t>(n);}
        ::close(file);
        return have==static_cast<std::size_t>(size)?static_cast<int>(have):-1;
    }
    // Which name holds the keys now. Asked first: the other calls go by what this found.
    Kind source() {
        for(auto& s:files_) {
            char name[pathRoom];struct stat facts{};
            if(!path(name,sizeof name,s))return Kind::Error;
            s.present=::stat(name,&facts)==0;
            if(!s.present && errno!=ENOENT)return Kind::Error;
        }
        return up::keysSource(exists(Kind::Main),exists(Kind::Temp),exists(Kind::Old));
    }
private:
    struct Slot {Kind kind;const char* page;bool present=false;};
    Slot files_[3]{{Kind::Main,keysPath},{Kind::Temp,keysTempPath},{Kind::Old,keysOldPath}};
    const char* root_;
    Slot* slot(Kind f) {for(auto& s:files_)if(s.kind==f)return &s;return nullptr;}
    bool path(char* out,std::size_t room,const Slot& s) const {return onCard(out,room,root_,s.page);}
};

// WI-FI + KEYS (src/upload_settings_app.h): the file read for what the page may show of it, or changed by what
// was typed there. The handheld's own steps (upload_keys.h): what is on the card is read whole or not at all,
// and a short read is a failure, never a shorter file to save again. The room is the caller's and is wiped.
struct KeysWork {char in[up::keysFileLongest];char out[up::keysFileLongest];up::Keys keys;};
struct KeysAnswer {KeysCard card=KeysCard::Failed;up::KeyStatus status{};};
// `edits` null: read. Otherwise save them.
inline KeysAnswer keysPage(const char* root,bool carded,const up::KeyEdits* edits,KeysWork& w) {
    KeysAnswer a;std::size_t length=0;
    if(!carded){a.card=KeysCard::NoCard;return a;}
    KeysDisk disk(root);const up::KeysFile from=disk.source();
    int n=0;bool readable=from!=up::KeysFile::Error,tooLong=false;
    if(readable && from!=up::KeysFile::None) {
        const long size=disk.size(from);
        if(size<0)readable=false;else tooLong=static_cast<std::size_t>(size)>=sizeof w.in;
        if(readable && !tooLong){n=disk.read(from,w.in,sizeof w.in-1);readable=n>=0;if(!readable)n=0;}
    }
    if(!readable)a.card=KeysCard::Failed;
    else if(tooLong)a.card=KeysCard::TooLong;
    else if(!edits) {
        up::parseKeys(w.in,static_cast<std::size_t>(n),w.keys);a.status=up::KeyStatus::of(w.keys);
        a.card=from!=up::KeysFile::None?KeysCard::Ready:KeysCard::NoFile;     // A missing file is no error: SAVE makes one.
    } else if(!(length=up::rewriteKeys(w.in,static_cast<std::size_t>(n),*edits,w.out,sizeof w.out)))a.card=KeysCard::TooLong;
    else {
        // `in` has been read into `out` by now, and is the room the new file is read back into.
        const bool ok=disk.source()==from && up::replaceKeys(disk,w.out,length,w.in,sizeof w.in);
        if(ok){up::parseKeys(w.out,length,w.keys);a.status=up::KeyStatus::of(w.keys);}
        a.card=ok?KeysCard::Saved:KeysCard::Failed;
    }
    wipe(&w,sizeof w);
    return a;
}
// The keys for a run. A change that power-off cut short leaves them under another name: all of the file or
// none of it, since a part of one would be sent as if it were the keys.
inline bool loadKeys(const char* root,bool carded,up::Keys& keys,View::Ended& why) {
    char text[up::keysFileLongest];int n=-1;
    if(carded) {
        KeysDisk disk(root);const up::KeysFile from=disk.source();
        if(from!=up::KeysFile::None && from!=up::KeysFile::Error)n=disk.read(from,text,sizeof text);
    }
    if(n<0){why=carded?View::NoKeysFile:View::NoCard;return false;}
    up::parseKeys(text,static_cast<std::size_t>(n),keys);
    wipe(text,sizeof text);
    return true;
}

// ---- The recordings and their marks ------------------------------------------------------------------
struct Found {uint16_t number;uint32_t size;bool rows;};      // `rows`: it holds a whole row after its two opening lines.
// A short recording is read to see whether it has a row; a longer one is taken to, the opening lines being a
// few hundred bytes at most. One that will not be read now is left for the sending to find out.
inline bool hasRows(const char* path,uint32_t size) {
    if(size>up::edgeBytes)return true;
    uint8_t first[up::edgeBytes];
    const int file=::open(path,O_RDONLY);
    if(file<0)return true;
    std::size_t have=0;
    while(have<size){const ssize_t n=::read(file,first+have,size-have);if(n<=0)break;have+=static_cast<std::size_t>(n);}
    ::close(file);
    const uint32_t head=up::headerEnd(first,have);
    return head && up::lastRowEnd(first,have,0)>head;
}
inline up::Recording recordingOf(const Found& f) {return {f.size,false,f.rows?0:f.size};}
// The closed recordings on the card, lowest number first: the drives' folders, and a handheld's files from
// before its folders. `openDrive`: the drive being written now, or less than nought. Returns how many, or
// less than nought when the card would not be read: a list with some of it missing would count a drive as
// never sent.
inline int listRecordings(const char* root,int openDrive,Found* found,std::size_t most) {
    std::size_t count=0;char path[pathRoom],file[pathRoom+40];struct stat facts{};
    if(!onCard(path,sizeof path,root,""))return -1;
    DIR* top=opendir(path);
    if(!top)return -1;
    for(struct dirent* entry;(entry=readdir(top));) {
        const char* name=entry->d_name;char marks[40];
        if(count>=most || std::strlen(name)!=24 || !up::marksName(marks,sizeof marks,name))continue;
        if(std::snprintf(file,sizeof file,"%s/%s",path,name)>=static_cast<int>(sizeof file) || stat(file,&facts)!=0 || !S_ISREG(facts.st_mode))continue;
        const uint32_t size=static_cast<uint32_t>(facts.st_size);
        found[count++]={static_cast<uint16_t>(std::atoi(name+17)),size,hasRows(file,size)};
    }
    closedir(top);
    if(!onCard(path,sizeof path,root,folders::drives))return -1;
    bool complete=true;
    if(DIR* drives=opendir(path)) {
        for(struct dirent* entry;(entry=readdir(drives));) {
            const int n=folders::driveNumber(entry->d_name);
            if(n<0 || n==openDrive)continue;
            const unsigned number=static_cast<unsigned>(n+folders::firstFolderId);
            if(!recordingPath(file,sizeof file,root,number,false)){complete=false;continue;}
            if(stat(file,&facts)!=0){if(errno!=ENOENT && errno!=ENOTDIR)complete=false;continue;}   // A drive with no sightings is no trouble.
            if(!S_ISREG(facts.st_mode))continue;
            if(count>=most){complete=false;continue;}
            const uint32_t size=static_cast<uint32_t>(facts.st_size);
            found[count++]={static_cast<uint16_t>(number),size,hasRows(file,size)};
        }
        closedir(drives);
    } else if(!(stat(path,&facts)!=0 && errno==ENOENT))return -1;          // No folder of drives yet is an empty one.
    if(!complete)return -1;
    std::sort(found,found+count,[](const Found& a,const Found& b){return a.number<b.number;});
    return static_cast<int>(count);
}
// What the marks beside a recording say of it as it is now. No marks file: nothing sent. False when there is one
// and it would not be read whole, or the card will not say: taken for nothing sent, all of it would go twice.
// `text` is the caller's room for them, upload_plan.h's marksRoom at least.
inline bool marksOf(const char* root,unsigned number,uint32_t size,char* text,std::size_t room,up::Marks& marks) {
    char path[pathRoom];struct stat facts{};
    marks=up::Marks{};
    if(!recordingPath(path,sizeof path,root,number,true))return false;
    if(stat(path,&facts)!=0)return errno==ENOENT;
    const int file=::open(path,O_RDONLY);
    if(file<0)return false;
    const std::size_t all=static_cast<std::size_t>(facts.st_size),want=std::min(all,room);std::size_t have=0;
    const bool there=::lseek(file,static_cast<off_t>(all-want),SEEK_SET)>=0;      // The newest lines; a line cut in two does not parse.
    while(there && have<want){const ssize_t n=::read(file,text+have,want-have);if(n<=0)break;have+=static_cast<std::size_t>(n);}
    ::close(file);
    if(!there || have<want)return false;
    marks=up::parseMarks(text,have,size);
    return true;
}
// One line added to a recording's marks, and on the card before this returns. After a line that power-off cut
// short (or an end that will not be read) it begins on a new one: joined to that, it would not parse either.
inline bool addMark(const char* root,unsigned number,const char* line,std::size_t bytes) {
    char path[pathRoom];
    if(!recordingPath(path,sizeof path,root,number,true))return false;
    const int file=::open(path,O_RDWR|O_CREAT|O_APPEND,0666);
    if(file<0)return false;
    const off_t end=::lseek(file,0,SEEK_END);char last='\n';
    if(end!=0 && (end<0 || ::lseek(file,end-1,SEEK_SET)<0 || ::read(file,&last,1)!=1))last=0;
    ::lseek(file,0,SEEK_END);
    bool ok=last=='\n' || ::write(file,"\n",1)==1;
    ok=ok && ::write(file,line,bytes)==static_cast<ssize_t>(bytes);
    ok=::fsync(file)==0 && ok;
    return ::close(file)==0 && ok;
}

// ---- How long the node link may be aside --------------------------------------------------------------
// The board's one radio is where its nodes meet. A node lets go of what it holds after three visits
// unanswered and forgets its board after fifteen, about forty seconds (firmware/xiao_c5_node), and another
// board may then take it. A spell on the network was held under that, at 25 seconds, and a drive of 7.5 MB
// could not be sent at all (2026-12-27). Nodes switched to a handheld and back were all here again in five seconds the
// same day, so by the owner's ruling the board stays on the network until the drive is sent. `mostMs` is what ends a run that never
// would: the radio is then back on the meeting channel for `restMs`, and a body not through is given up for
// this run and counted. A recording of many bodies outlasts a spell, and is not to be cut for that: a body is
// begun only with `beginLeastMs` of the spell left and the time a slow one of its length takes, and otherwise
// waits for the next spell. `answerMostMs` is a handheld's: a service may take a while over a long file.
// `earlyMostMs`: for one that answers before it has it all.
struct Aside {
    uint32_t mostMs=600000,joinMostMs=12000,restMs=10000,beginLeastMs=8000,answerMostMs=180000,earlyMostMs=5000;
    uint32_t left(uint32_t now,uint32_t since) const {const uint32_t gone=now-since;return gone>=mostMs?0:mostMs-gone;}
    // The slowest sending measured is 56 KB/s, and a service has gone through what it was sent as slowly before it
    // answered (0.9 MB in 15 s): so twice the bytes at that pace.
    uint32_t needMs(uint32_t bytes) const {return beginLeastMs+bytes/56*2;}
    bool mayBegin(uint32_t now,uint32_t since,uint32_t bytes=0) const {return left(now,since)>=needMs(bytes);}
};
// SEND as it is tapped: begun, or refused at once with a word. It never waits to begin by itself later.
enum class Begin : uint8_t {Start,Recording,RadioBusy};
constexpr Begin begin(bool recording,bool updatingNodes,bool radioAway) {return recording?Begin::Recording:updatingNodes || radioAway?Begin::RadioBusy:Begin::Start;}
// The radio brought back to the meeting channel after a network, a step at a time and never given up: until
// the channel is taken the node link stays aside and nothing says it is back. A channel refused twenty times
// running has the network left again first, in case it was joined again behind the leaving.
class LinkReturn {
public:
    enum class Do : uint8_t {Nothing,Disconnect,Forget,Channel};
    static constexpr uint32_t settleMs=300,everyMs=50;static constexpr unsigned againAfter=20;
    void begin(uint32_t now) {stage_=1;at_=now;tries_=0;refusedRun_=0;}
    bool going() const {return stage_!=0;}
    uint32_t tries() const {return tries_;}
    // What to do now. Disconnect: leave the network. Forget: blank what the radio keeps of it. Channel: ask for the meeting channel, and say how it went.
    Do next(uint32_t now) {
        switch(stage_) {
        case 1: stage_=2;at_=now;return Do::Disconnect;
        case 2: if(now-at_<settleMs)return Do::Nothing;stage_=3;at_=now-everyMs;return Do::Forget;
        case 3: if(now-at_<everyMs)return Do::Nothing;at_=now;if(refusedRun_>=againAfter){refusedRun_=0;return Do::Disconnect;}return Do::Channel;
        default: return Do::Nothing;
        }
    }
    void channel(bool taken) {++tries_;if(taken)stage_=0;else ++refusedRun_;}
private:
    uint8_t stage_=0;uint32_t at_=0,tries_=0;unsigned refusedRun_=0;
};

// ---- What only a board has ---------------------------------------------------------------------------
// The network, the clock and the compressor. On the board: its radio, a checked connection (TLS, the server's
// certificate against the built-in bundle) and the compressor in the chip's ROM. At the desk: a made-up one
// that keeps what it was given.
// Where a compressor's work is kept: not in memory, for a board with everything running had 192 KB of external
// memory in one piece where a body of 10 MB packs to more than a megabyte, and it went unpacked.
struct PackedStore {
    virtual ~PackedStore()=default;
    virtual bool keep(const void* bytes,std::size_t count)=0;   // Put after what is there. False: no room, no card, or it no longer pays.
    virtual bool kept()=0;                                      // All of it is on the card, to be read again.
    virtual uint32_t bytes() const=0;
    // From `at` on: how many bytes there are at `out`, which hold until the next call. Less than one: it cannot be read.
    virtual int read(uint32_t at,const uint8_t*& out)=0;
};
struct Wire {
    virtual ~Wire()=default;
    virtual void lock() {}                  // Around the view, which the run changes and the pages' loop reads.
    virtual void unlock() {}
    virtual uint32_t ms()=0;
    virtual void wait(uint32_t ms)=0;
    virtual bool recording()=0;             // A recording has begun: the radio is wanted, and the run ends.
    // The card's gate (src/manager_mount.h): the run is not the card's own task, so it comes in for each turn
    // at the card and goes out again, and the card is never unmounted under it. False: no card to use now.
    // The generation counts mounts: a file opened on an earlier one is forgotten, never closed.
    virtual bool cardEnter() {return true;}
    virtual void cardLeave() {}
    virtual uint32_t cardGeneration() {return 0;}
    // The network of these keys joined, by its name and passphrase. It waits, and gives up when `stop` is set.
    // The node link is put aside from here until leave(), which is called whether this was true or not.
    virtual bool join(const up::Keys& keys,const std::atomic<bool>& stop,uint32_t mostMs)=0;   // Waits `mostMs` at most.
    virtual void leave()=0;
    virtual bool joined()=0;
    virtual bool open(const char* host,uint32_t mostMs)=0;  // A checked connection to this host's port 443, in `mostMs` at most.
    virtual bool write(const void* bytes,std::size_t count,uint32_t mostMs)=0;   // All of it, in `mostMs` at most.
    // What the far end says, until it closes the connection, `room` is full, `stop` is set or `mostMs` are gone. How many bytes.
    virtual std::size_t answer(char* out,std::size_t room,const std::atomic<bool>& stop,uint32_t mostMs)=0;
    virtual void close()=0;
    // A body packed for the way (zip_one.h says what goes round it). Begin, feed every byte, end: what is made
    // is put in `store`, which outlasts packFree(). A wire with no compressor says false to begin and the
    // body goes as it is. `rawBytes` and `crc` are the body's own, for a wire that checks its work: it ends the
    // store with kept() and reads it again. packFree() is called once for each begin that was true.
    virtual bool packBegin(uint32_t rawBytes,PackedStore& store) {(void)rawBytes;(void)store;return false;}
    virtual bool packFeed(const uint8_t* bytes,std::size_t count) {(void)bytes;(void)count;return false;}
    virtual bool packEnd(uint32_t rawBytes,uint32_t crc) {(void)rawBytes;(void)crc;return false;}
    virtual void packFree() {}
};

// What the last SEND was for: one recording, the drives ticked, or all that are due.
struct Asked {
    uint32_t onlyFile=0;                                        // One recording, by its number and one; 0 for none named.
    uint32_t onlyFileBytes=0;                                   // Its length, when it was named from a drive's own page; 0 for any.
    uint16_t ticked[FilesApp::mostPicked]{};std::size_t tickedCount=0;   // Or the drives ticked, by the numbers their recordings go by.
    bool named() const {return onlyFile || tickedCount;}
    bool chosen(const Found& f) const {
        if(tickedCount)return std::find(ticked,ticked+tickedCount,f.number)!=ticked+tickedCount;
        return !onlyFile || (f.number+1u==onlyFile && (!onlyFileBytes || f.size==onlyFileBytes));
    }
    // As the page has it after SEND, read the way the handheld reads it before it restarts. DRIVE's own SEND is
    // not offered on this board, so no length comes with a name.
    static Asked of(const FilesApp& files) {
        Asked a;char marks[40];const char* one=files.uploadFile();
        a.onlyFile=one[0] && up::marksName(marks,sizeof marks,one)?static_cast<uint32_t>(std::atoi(one+17))+1:0;
        a.tickedCount=std::min(files.uploadDriveCount(),FilesApp::mostPicked);
        for(std::size_t i=0;i<a.tickedCount;++i)a.ticked[i]=static_cast<uint16_t>(folders::firstFolderId+files.uploadDrives()[i]);
        return a;
    }
};

// A run's counts, for the board's one line.
struct Tally {
    uint32_t tries=0;                   // Requests begun: a connection asked for.
    uint32_t sent=0,refused=0;          // Bodies a service took, and bodies one refused for good. Each has its mark.
    uint32_t later=0;                   // Bodies left for another run.
    uint32_t cut=0;                     // Of those, bodies given up because the spell on the network ended: too long to go from this board.
    uint32_t spells=0,asideMs=0,asideLongestMs=0;   // Times the network was joined, and how long the node link was aside for it, in all and at the most.
    uint32_t bytes=0;                   // What the connections took of all that was written to them.
    uint32_t packed=0;                  // Bodies that went as a zip.
    uint32_t notMarked=0;               // Marks the card would not take: that body is due again.
    uint16_t drives=0,asked=0,left=0;   // Drives sent to every service they were due at, of how many; and how many are still owed.
    uint16_t recordings=0;              // Closed recordings on the card.
    // What came of each service, in up::Service's order: a line for each on the cable.
    struct Each {
        uint32_t tries=0,opened=0,whole=0;  // Connections asked for, those made, and requests written to their end.
        uint32_t early=0;                   // Answers read from a service that stopped listening before the end.
        uint32_t cut=0,bytes=0,ms=0;        // As above; and how long its tries took, waits between them left out.
        int status=0;                       // Its last answer's; 0 for none.
        uint8_t verdict=0;                  // up::Verdict of its last body, and one; 0 when nothing was due.
    } each[up::serviceCount];
    uint8_t stopped=0;                  // Services that said to stop asking: a key refused, or the day's allowance used.
    int lastStatus=0;                   // The last status a service answered with; 0 for none.
    bool joined=false;
    View::Ended ended=View::Never;
};

// One turn at the card.
struct AtCard {Wire& wire;bool in;explicit AtCard(Wire& w):wire(w),in(w.cardEnter()) {} ~AtCard() {if(in)wire.cardLeave();}};

// The packed body in a file of its own at the card's top, written and read a page of ioBytes at a time. Held open
// from begin() to drop(), which takes it off the card. On another mount than it was begun on it is nothing: the
// file is neither read, closed nor removed. One left by a power cut is written over by the next.
class PackedFile final : public PackedStore {
public:
    PackedFile(const char* root,Wire& wire,uint8_t* page):root_(root),wire_(wire),page_(page) {}
    // `under`: a body packed to this many bytes or more does not pay.
    bool begin(uint32_t under) {
        drop();
        AtCard card(wire_);char path[pathRoom];
        if(!card.in || !onCard(path,sizeof path,root_,packedPath))return false;
        file_=::open(path,O_RDWR|O_CREAT|O_TRUNC,0644);
        card_=wire_.cardGeneration();under_=under;
        return file_>=0;
    }
    bool keep(const void* bytes,std::size_t count) override {
        if(file_<0 || bad_)return false;
        if(count>=under_-std::min(under_,bytes_)){bad_=true;return false;}
        const auto* from=static_cast<const uint8_t*>(bytes);
        while(count) {
            const std::size_t n=std::min(count,ioBytes-held_);
            std::memcpy(page_+held_,from,n);held_+=n;bytes_+=static_cast<uint32_t>(n);from+=n;count-=n;
            if(held_==ioBytes && !flush())return false;
        }
        return true;
    }
    bool kept() override {
        if(file_<0 || bad_ || !flush())return false;
        AtCard card(wire_);
        if(!mine(card.in) || ::fsync(file_)!=0)bad_=true;
        at_=none;done_=!bad_;
        return done_;
    }
    uint32_t bytes() const override {return bytes_;}
    int read(uint32_t at,const uint8_t*& out) override {
        if(file_<0 || !done_ || at>=bytes_)return -1;
        const uint32_t start=at-at%static_cast<uint32_t>(ioBytes),size=std::min<uint32_t>(ioBytes,bytes_-start);
        if(start!=at_) {
            AtCard card(wire_);at_=none;
            if(!mine(card.in) || ::lseek(file_,static_cast<off_t>(start),SEEK_SET)<0)return -1;
            for(uint32_t got=0;got<size;) {
                const ssize_t n=::read(file_,page_+got,size-got);
                if(n<=0)return -1;
                got+=static_cast<uint32_t>(n);
            }
            at_=start;
        }
        out=page_+(at-start);
        return static_cast<int>(size-(at-start));
    }
    void drop() {
        if(file_>=0) {
            AtCard card(wire_);char path[pathRoom];
            if(mine(card.in)){::close(file_);if(onCard(path,sizeof path,root_,packedPath))::unlink(path);}
        }
        file_=-1;held_=0;bytes_=0;at_=none;bad_=done_=false;
    }
private:
    static constexpr uint32_t none=0xFFFFFFFFu;
    bool mine(bool in) const {return in && card_==wire_.cardGeneration();}
    bool flush() {
        AtCard card(wire_);
        if(!mine(card.in)){bad_=true;return false;}
        for(std::size_t put=0;put<held_;) {
            const ssize_t n=::write(file_,page_+put,held_-put);
            if(n<=0){bad_=true;return false;}
            put+=static_cast<std::size_t>(n);
        }
        held_=0;return true;
    }
    const char* root_;Wire& wire_;uint8_t* page_;
    int file_=-1;uint32_t card_=0,under_=0,bytes_=0,at_=none;std::size_t held_=0;bool bad_=false,done_=false;
};

class Run {
public:
    // `found`: room for mostFound recordings. `work`: workBytes, the card's buffer, the packed file's and an answer's.
    Run(const char* root,Wire& wire,Found* found,uint8_t* work)
        :root_(root),wire_(wire),found_(found),io_(work),answer_(reinterpret_cast<char*>(work)+2*ioBytes),body_(answer_+answerBytes),store_(root,wire,work+ioBytes) {
        body_[0]=0;view_.stays=true;
        for(std::size_t s=0;s<up::serviceCount;++s)view_.service[s].described=up::described[s];
    }
    // Before a run, while none is going on: what was asked, whether the card is there, and the drive being
    // written now (less than nought for none). A CANCEL from before is forgotten.
    void ask(const Asked& asked,bool carded,int openDrive) {asked_=asked;carded_=carded;openDrive_=openDrive;cancelled_.store(false);}
    void cancel() {cancelled_.store(true);}
    bool cancelled() const {return cancelled_.load();}
    // A SEND that was not begun, and why: the page is told in its own words.
    void refuse(View::Ended why) {show([&](View& v){v.state=View::Idle;v.ended=why;v.sentNow=v.askedNow=0;});}
    View view() {wire_.lock();const View copy=view_;wire_.unlock();return copy;}
    uint32_t revision() const {return revision_.load();}
    const Tally& tally() const {return tally_;}                 // Read once the run is over.
    // A long recording cut at these limits; upload_plan.h's unless a test says otherwise.
    void limits(uint32_t mostBytes,uint32_t mostRows) {mostBytes_=mostBytes;mostRows_=mostRows;}
    void aside(const Aside& rule) {aside_=rule;}

    // One run: a count of what is due, and with `send` the sending. It returns when it is over.
    void run(bool send) {
        up::Keys keys;View::Ended ended=View::Never;
        unsigned sentFiles=0,left=0;
        if(send) {
            tally_=Tally{};cuts_.forget();                      // A recording may be another by now.
            // No restart stands between two runs here: what the last one came to goes when the next begins.
            show([](View& v){v.state=View::Starting;v.ended=View::Never;v.sentNow=v.askedNow=0;v.job=v.jobs=0;v.to=View::services;v.percent=0;for(auto& s:v.service)s.stopped=false;});
        }
        bool haveKeys=false;
        {AtCard card(wire_);haveKeys=loadKeys(root_,carded_ && card.in,keys,ended);}
        unsigned due=haveKeys?count(keys,true):0;
        bool foundChosen=false;
        if(send && haveKeys && asked_.named())due=owed(keys,foundChosen);
        if(!haveKeys)show([](View& v){v.network=false;for(auto& s:v.service)s=View::Service{};for(std::size_t s=0;s<up::serviceCount;++s)v.service[s].described=up::described[s];});
        if(send && haveKeys) {
            if(asked_.named() && !foundChosen)ended=View::DriveUnavailable;
            else if(!keys.network())ended=View::NoNetworkName;
            else if(due) {
                show([&](View& v){v.state=View::Joining;v.jobs=static_cast<uint16_t>(due);});
                tally_.joined=joinSpell(keys);
                if(!tally_.joined)ended=View::NotJoined;
                else {
                    show([](View& v){v.state=View::Sending;});
                    unsigned job=0;bool stopped[up::serviceCount]{};
                    // A drive at a time, to every service it is owed to, so one counted as sent is done with.
                    // Over when cancelled, off the network, or a recording has begun: the radio is wanted.
                    for(std::size_t i=0;i<foundCount_ && !over();++i) {
                        if(!asked_.chosen(found_[i]))continue;
                        bool begun=false,whole=true;
                        for(const up::Service service:order) {
                            const std::size_t s=static_cast<std::size_t>(service);
                            if(!up::takesPart(service,asked_.named()))continue;
                            bool known=false;const up::Marks marks=marked(found_[i].number,found_[i].size,&known);
                            if(up::due(service,keys,recordingOf(found_[i]),marks)!=up::Due::Yes)continue;
                            if(!known){whole=false;++tally_.later;continue;}      // It may have had it.
                            if(!begun){begun=true;++job;show([&](View& v){v.job=static_cast<uint16_t>(job);v.percent=0;});}
                            if(stopped[s] || over()){whole=false;continue;}
                            // Not enough of this spell left for a body: back to the nodes first, then the network again.
                            if(!aside_.mayBegin(wire_.ms(),asideSince_) && !rest(keys)){whole=false;continue;}
                            show([&](View& v){v.to=static_cast<uint8_t>(s);v.phase=View::Moving;v.percent=0;});
                            each_=&tally_.each[s];
                            const up::Verdict verdict=sendOne(service,keys,found_[i]);
                            each_->verdict=static_cast<uint8_t>(static_cast<unsigned>(verdict)+1);
                            if(verdict!=up::Verdict::Sent)whole=false;
                            else show([&](View& v){++v.service[s].ran;});
                            if(verdict==up::Verdict::StopService){stopped[s]=true;++tally_.stopped;show([&](View& v){v.service[s].stopped=true;});}
                        }
                        if(begun && whole)++sentFiles;
                    }
                    show([](View& v){v.to=View::services;});
                    closeFile();
                    ended=View::Done;
                }
                show([](View& v){v.state=View::Finishing;});
                leaveSpell();                                   // Joined or not: the node link is brought back.
            } else ended=View::Done;
            left=count(keys,false);
            if(asked_.named())left=owed(keys,foundChosen);      // Of what was asked for, not of the whole card.
        }
        keys.wipe();
        if(send){tally_.ended=ended;tally_.drives=static_cast<uint16_t>(sentFiles);tally_.asked=static_cast<uint16_t>(due);tally_.left=static_cast<uint16_t>(left);}
        tally_.recordings=static_cast<uint16_t>(foundCount_);
        show([&](View& v) {
            v.state=View::Idle;
            if(send || !haveKeys)v.ended=ended;                 // A count that went well leaves the last run's word standing.
            if(send){v.sentNow=static_cast<uint16_t>(sentFiles);v.askedNow=static_cast<uint16_t>(due);}
        });
    }

private:
    template<class Change> void show(Change change) {wire_.lock();change(view_);wire_.unlock();revision_.fetch_add(1);}
    // A spell on the network: the node link is aside from the joining until the leaving is done.
    bool joinSpell(const up::Keys& keys) {
        lost_=false;asideSince_=wire_.ms();inSpell_=true;++tally_.spells;
        return wire_.join(keys,cancelled_,aside_.joinMostMs);
    }
    void leaveSpell() {
        wire_.leave();
        if(!inSpell_)return;
        inSpell_=false;
        const uint32_t was=wire_.ms()-asideSince_;tally_.asideMs+=was;if(was>tally_.asideLongestMs)tally_.asideLongestMs=was;
    }
    // Back with the nodes for a while, then the network again. False: the run is over (cancelled, recording, not joined again).
    bool rest(const up::Keys& keys) {
        show([](View& v){v.state=View::Resting;v.to=View::services;});
        leaveSpell();
        for(uint32_t waited=0;waited<aside_.restMs;waited+=250){if(cancelled_.load() || wire_.recording()){lost_=true;return false;}wire_.wait(250);}
        show([](View& v){v.state=View::Joining;});
        if(!joinSpell(keys)){lost_=true;return false;}
        show([](View& v){v.state=View::Sending;});
        return true;
    }
    bool over() {return lost_ || cancelled_.load() || !wire_.joined() || wire_.recording();}
    bool spent() {return aside_.left(wire_.ms(),asideSince_)==0;}
    // With no card, or marks that will not be read, they are not `known`: counted as due, and nothing is sent on that.
    up::Marks marked(unsigned number,uint32_t size,bool* known=nullptr) {
        AtCard card(wire_);up::Marks marks;const bool read=card.in && marksOf(root_,number,size,reinterpret_cast<char*>(io_),ioBytes,marks);
        if(known)*known=read;
        return marks;
    }
    // What is on the card for each service, by the marks. Returns how many recordings are due: those SEND ALL
    // would send to any service, and one asked for by name if any service at all is owed it.
    unsigned count(const up::Keys& keys,bool listAgain) {
        if(listAgain){AtCard card(wire_);const int n=card.in?listRecordings(root_,openDrive_,found_,mostFound):-1;foundCount_=n<0?0:static_cast<std::size_t>(n);}
        View::Service totals[up::serviceCount];unsigned due=0;
        for(std::size_t s=0;s<up::serviceCount;++s){totals[s].key=keys.present(static_cast<up::Service>(s));totals[s].described=up::described[s];totals[s].sendAll=up::inSendAll[s];}
        for(std::size_t i=0;i<foundCount_;++i) {
            const up::Marks marks=marked(found_[i].number,found_[i].size);bool owes=false;
            for(std::size_t s=0;s<up::serviceCount;++s) {
                switch(up::due(static_cast<up::Service>(s),keys,recordingOf(found_[i]),marks)) {
                case up::Due::Yes: ++totals[s].due;if(up::takesPart(static_cast<up::Service>(s),asked_.named() && asked_.chosen(found_[i])))owes=true;break;
                case up::Due::Sent: ++totals[s].sent;break;
                case up::Due::Refused: case up::Due::TooLarge: ++totals[s].refused;break;
                default: break;
                }
            }
            if(owes)++due;
        }
        show([&](View& v){v.network=keys.network();for(std::size_t s=0;s<up::serviceCount;++s){const bool stopped=v.service[s].stopped;v.service[s]=totals[s];v.service[s].stopped=stopped;}});
        return due;
    }
    // How many of the recordings asked for some service with a key is still owed. `any`: one of them is on the card.
    unsigned owed(const up::Keys& keys,bool& any) {
        unsigned due=0;
        for(std::size_t i=0;i<foundCount_;++i)if(asked_.chosen(found_[i])) {
            any=true;const up::Marks marks=marked(found_[i].number,found_[i].size);
            for(const up::Service service:order)if(up::due(service,keys,recordingOf(found_[i]),marks)==up::Due::Yes){++due;break;}
        }
        return due;
    }

    // The recording being sent, kept open from one read to the next and let go before its marks are written.
    // After another mount its number may be another file's: then it is forgotten, not closed. Opened again, it is read
    // on only if it is as long as the one the cuts are of: another card may hold another recording of the same number,
    // and one body would be made of both.
    void closeFile() {
        if(file_>=0){AtCard card(wire_);if(card.in && fileCard_==wire_.cardGeneration())::close(file_);}
        file_=-1;
    }
    int readAt(unsigned number,uint32_t offset,uint8_t* out,std::size_t room) {
        AtCard card(wire_);
        if(!card.in)return -1;
        if(file_>=0 && fileCard_!=wire_.cardGeneration())file_=-1;
        if(file_<0 || fileNumber_!=number) {
            if(file_>=0)::close(file_);
            file_=-1;
            char path[pathRoom];
            if(!recordingPath(path,sizeof path,root_,number,false))return -1;
            file_=::open(path,O_RDONLY);
            if(file_<0)return -1;
            struct stat facts{};
            if(::fstat(file_,&facts)!=0 || static_cast<uint32_t>(facts.st_size)!=cuts_.size){::close(file_);file_=-1;return -1;}
            fileNumber_=number;fileAt_=0;fileCard_=wire_.cardGeneration();
        }
        if(fileAt_!=offset){if(::lseek(file_,static_cast<off_t>(offset),SEEK_SET)<0)return -1;fileAt_=offset;}
        const ssize_t n=::read(file_,out,room);
        if(n>0)fileAt_+=static_cast<uint32_t>(n);
        return static_cast<int>(n);
    }
    bool put(const void* bytes,std::size_t count) {
        if(!count)return true;
        if(spent()){cut_=true;return false;}                    // The spell is over: the nodes are not kept waiting for this body.
        if(!wire_.write(bytes,count,aside_.left(wire_.ms(),asideSince_))){if(spent())cut_=true;else broke_=true;return false;}
        tally_.bytes+=static_cast<uint32_t>(count);each_->bytes+=static_cast<uint32_t>(count);return true;
    }
    void moved(up::Way& way,uint32_t by) {
        const uint8_t was=way.percent();way.moved(by);
        if(way.percent()!=was)show([&](View& v){v.percent=way.percent();});
    }
    // What is done with a body now, for the page: the percent goes on from where it was.
    void phase(View::Phase what,const up::Way& way) {show([&](View& v){v.phase=what;v.percent=way.percent();});}
    bool writeFile(unsigned number,uint32_t begin,uint32_t end,up::Way& way) {
        for(uint32_t at=begin;at<end;) {
            const int n=readAt(number,at,io_,std::min<uint32_t>(ioBytes,end-at));
            if(n<=0 || cancelled_.load() || !put(io_,static_cast<std::size_t>(n)))return false;
            at+=static_cast<uint32_t>(n);moved(way,static_cast<uint32_t>(n));
        }
        return true;
    }
    struct Packed {zip::Contents is;};
    // False when the wire has no compressor or no room, or it would not pay: the recording then goes as it is.
    bool pack(unsigned number,uint32_t headEnd,uint32_t begin,uint32_t end,Packed& packed,up::Way& way) {
        const uint32_t total=headEnd+(end-begin);
        if(!store_.begin(total))return false;
        if(!wire_.packBegin(total,store_)){store_.drop();return false;}
        way.step({begin,end},up::Way::Packing,total);phase(View::Packing,way);
        bool ok=true;
        const struct {uint32_t from,to;} pieces[]={{0,headEnd},{begin,end}};
        for(const auto& piece:pieces)for(uint32_t at=piece.from;ok && at<piece.to;) {
            const int n=readAt(number,at,io_,std::min<uint32_t>(ioBytes,piece.to-at));
            ok=n>0 && !cancelled_.load() && wire_.packFeed(io_,static_cast<std::size_t>(n));
            if(!ok)break;
            packed.is.crc=zip::crc32(packed.is.crc,io_,static_cast<std::size_t>(n));
            packed.is.rawBytes+=static_cast<uint32_t>(n);at+=static_cast<uint32_t>(n);moved(way,static_cast<uint32_t>(n));
        }
        ok=ok && packed.is.rawBytes==total && !cancelled_.load() && wire_.packEnd(packed.is.rawBytes,packed.is.crc);
        wire_.packFree();                                       // The compressor's memory is wanted for the connection.
        packed.is.packedBytes=store_.bytes();
        ok=ok && packed.is.packedBytes && packed.is.packedBytes<packed.is.rawBytes;
        if(!ok){store_.drop();packed=Packed{};}
        return ok;
    }
    bool writePacked(const Packed& packed,up::Way& way) {
        for(uint32_t at=0;at<packed.is.packedBytes;) {
            const uint8_t* bytes=nullptr;const int n=store_.read(at,bytes);
            if(n<=0 || cancelled_.load() || !put(bytes,static_cast<std::size_t>(n)))return false;
            at+=static_cast<uint32_t>(n);moved(way,static_cast<uint32_t>(n));
        }
        return true;
    }
    // One request and its answer. The body is the request's `before`, the file from 0 to `headEnd`, the file
    // from `begin` to `end` (or, with `packed`, those bytes instead of both), and the request's `after`.
    // Returns the HTTP status, or 0 if the connection failed; what was read of the answer's body is in body_.
    int exchange(up::Request& request,unsigned number,uint32_t headEnd,uint32_t begin,uint32_t end,const Packed* packed,up::Way& way) {
        body_[0]=0;++tally_.tries;++each_->tries;cut_=broke_=false;
        if(!wire_.open(request.host,aside_.left(wire_.ms(),asideSince_))){if(spent())cut_=true;request.wipe();wire_.close();return 0;}
        ++each_->opened;
        int status=0;
        bool sent=put(request.head,request.headBytes);
        request.wipe();                                         // The head carries the key: gone as soon as it is sent.
        sent=sent && put(request.before,request.beforeBytes) &&
             (packed?writePacked(*packed,way):writeFile(number,0,headEnd,way) && writeFile(number,begin,end,way)) &&
             put(request.after,request.afterBytes);
        // A service that will not have the file may say so and close while it is still being written: the writing
        // breaks, and what it said is there to be read. Not read, a refusal looked like a bad line and was tried
        // three times over (2026-12-27).
        if(sent || (broke_ && !cancelled_.load())) {
            if(sent){++each_->whole;show([](View& v){v.phase=View::Waiting;});}
            // The answer: a service may take a while over a long file before it says anything.
            const uint32_t most=std::min(aside_.left(wire_.ms(),asideSince_),sent?aside_.answerMostMs:aside_.earlyMostMs);
            const std::size_t got=std::min(wire_.answer(answer_,answerBytes-1,cancelled_,most),answerBytes-1);
            if(!got && spent())cut_=true;
            answer_[got]=0;
            if(!std::strncmp(answer_,"HTTP/1.",7) && got>12)status=std::atoi(answer_+9);
            if(const char* text=std::strstr(answer_,"\r\n\r\n"))std::snprintf(body_,bodyBytes,"%s",text+4);
            if(!sent) {
                if(status)++each_->early;
                if(status<400){status=0;body_[0]=0;}        // It has not the whole file, whatever it says: never taken for sent.
            }
        }
        wire_.close();
        if(status)tally_.lastStatus=each_->status=status;
        return status;
    }
    // The recording as findCuts() reads it.
    struct CardFile {
        Run& run;unsigned number;
        int read(uint32_t at,uint8_t* out,std::size_t room) {return run.readAt(number,at,out,room);}
        bool stopped() {return run.over();}
        uint32_t card() {return run.wire_.cardGeneration();}
        void alive() {}                                         // The spell is this board's patience, and is looked at before each body.
    };
    up::Verdict later() {++tally_.later;return up::Verdict::Later;}
    // One recording to one service. Returns the worst verdict of its parts.
    up::Verdict sendOne(up::Service service,const up::Keys& keys,const Found& file) {
        // Whole rows only: a last row cut short by power-off is left out.
        CardFile from{*this,file.number};
        up::findCuts(cuts_,from,file.number,file.size,io_,ioBytes,mostBytes_,mostRows_);
        if(!cuts_.goesTo(service))return later();
        const unsigned count=cuts_.count;const uint32_t headerBytes=cuts_.headerBytes;
        bool known=false;const up::Marks marks=marked(file.number,file.size,&known);
        if(!known)return later();
        up::Way way(cuts_.rows());up::Verdict worst=up::Verdict::Sent;
        for(unsigned part=1;part<=count;++part) {
            if(marks.partSent(service,file.size,part,count))continue;
            const up::Cutter::Part rows=cuts_.part[part-1];const uint32_t sendBytes=cuts_.bodyBytes(part);
            if(over())return later();
            // Not enough of this spell left for this body: back to the nodes first, then the network again.
            if(!aside_.mayBegin(wire_.ms(),asideSince_,sendBytes)) {
                if(!rest(keys))return later();
                show([&](View& v){v.to=static_cast<uint8_t>(service);v.phase=View::Moving;v.percent=way.percent();});
            }
            if(!cuts_.of(file.number,file.size,wire_.cardGeneration()))return later();     // Another card since, perhaps.
            // The name the service is given: the handheld's for the same drive, so the same drive sent from
            // either board is the same file to a service.
            char sendAs[48];up::bodyName(sendAs,sizeof sendAs,file.number%static_cast<unsigned>(folders::firstFolderId),part,count);
            up::Verdict verdict=up::Verdict::Again;int status=0;unsigned tries=0;
            // WiGLE is the far one and says it takes a zip. The others do not say so.
            Packed packed;const bool asZip=service==up::Service::Wigle && pack(file.number,headerBytes,rows.begin,rows.end,packed,way);
            struct LetGo {PackedFile& store;~LetGo(){store.drop();}} letGo{store_};
            if(cancelled_.load())return later();
            while(verdict==up::Verdict::Again) {
                up::Request request=service==up::Service::Wardrift?up::wardriftRequest(keys,sendAs,sendBytes):
                                    service==up::Service::WdgWars?up::wdgwarsRequest(keys,sendAs,sendBytes):
                                    asZip?up::wigleRequest(keys,sendAs,packed.is.packedBytes,&packed.is):up::wigleRequest(keys,sendAs,sendBytes);
                if(!request.ok()){request.wipe();return later();}
                way.step(rows,asZip?up::Way::SendingPacked:up::Way::Sending,asZip?packed.is.packedBytes:sendBytes);phase(View::Moving,way);
                const uint32_t since=wire_.ms();
                status=exchange(request,file.number,headerBytes,rows.begin,rows.end,asZip?&packed:nullptr,way);
                each_->ms+=wire_.ms()-since;
                verdict=up::judge(service,status,body_);
                ++tries;
                if(cut_){verdict=up::Verdict::Later;++tally_.cut;++each_->cut;break;}   // Not tried again in this run: it would be cut again.
                if(verdict!=up::Verdict::Again)break;
                const uint32_t wait=up::waitMs(tries);
                if(!wait || cancelled_.load() || !wire_.joined() || aside_.left(wire_.ms(),asideSince_)<wait+aside_.beginLeastMs){verdict=up::Verdict::Later;break;}
                wire_.wait(wait);
            }
            if(verdict==up::Verdict::Sent || verdict==up::Verdict::Refused) {
                char line[64];
                const std::size_t n=up::markLine(line,sizeof line,service,file.size,part,count,verdict==up::Verdict::Sent?up::Outcome::Sent:up::Outcome::Refused,status);
                closeFile();
                store_.drop();                                  // Before the mark: on a card all but full it may have the room the mark needs.
                {AtCard card(wire_);if(!n || !card.in || !addMark(root_,file.number,line,n))++tally_.notMarked;}
                ++(verdict==up::Verdict::Sent?tally_.sent:tally_.refused);
                if(asZip && verdict==up::Verdict::Sent)++tally_.packed;
            } else if(verdict==up::Verdict::Later)++tally_.later;
            if(verdict!=up::Verdict::Sent){worst=verdict;break;}
        }
        return worst;
    }

    const char* root_;Wire& wire_;Found* found_;std::size_t foundCount_=0;
    uint8_t* io_;char* answer_;char* body_;
    PackedFile store_;
    Asked asked_{};bool carded_=false;int openDrive_=-1;
    std::atomic<bool> cancelled_{false};std::atomic<uint32_t> revision_{0};
    View view_{};Tally tally_{};
    Aside aside_{};uint32_t asideSince_=0;bool inSpell_=false,lost_=false,cut_=false,broke_=false;Tally::Each* each_=&tally_.each[0];
    int file_=-1;unsigned fileNumber_=0;uint32_t fileAt_=0,fileCard_=0;
    up::Cuts cuts_{};                                           // The recording in hand's, from one service to the next.
    uint32_t mostBytes_=up::bodyMostBytes,mostRows_=up::bodyMostRows;
};
} // namespace lookout::manager::sending
