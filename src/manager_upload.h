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
//                   handheld's order, the network left. CANCEL, a recording begun or the network lost ends it
//                   after the body in hand; the network is left whichever way it ends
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
inline constexpr std::size_t workBytes=ioBytes+answerBytes+bodyBytes;      // One block: the card's buffer, an answer, the answer's body.
inline constexpr char keysPath[]="/lookout_upload.cfg",keysTempPath[]="/lookout_upload.tmp",keysOldPath[]="/lookout_upload.old";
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
// What the marks beside a recording say of it as it is now. No marks file: nothing sent.
inline up::Marks marksOf(const char* root,unsigned number,uint32_t size) {
    char path[pathRoom],text[2048];struct stat facts{};
    if(!recordingPath(path,sizeof path,root,number,true) || stat(path,&facts)!=0)return {};
    const int file=::open(path,O_RDONLY);
    if(file<0)return {};
    if(static_cast<std::size_t>(facts.st_size)>sizeof text)::lseek(file,facts.st_size-static_cast<off_t>(sizeof text),SEEK_SET);   // The newest lines; a line cut in two does not parse.
    std::size_t have=0;
    while(have<sizeof text){const ssize_t n=::read(file,text+have,sizeof text-have);if(n<=0)break;have+=static_cast<std::size_t>(n);}
    ::close(file);
    return have?up::parseMarks(text,have,size):up::Marks{};
}
// One line added to a recording's marks, and on the card before this returns.
inline bool addMark(const char* root,unsigned number,const char* line,std::size_t bytes) {
    char path[pathRoom];
    if(!recordingPath(path,sizeof path,root,number,true))return false;
    const int file=::open(path,O_WRONLY|O_CREAT|O_APPEND,0666);
    if(file<0)return false;
    ::lseek(file,0,SEEK_END);
    bool ok=::write(file,line,bytes)==static_cast<ssize_t>(bytes);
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
// this run and counted. A body is begun only with `beginLeastMs` of the spell left. `answerMostMs` is a
// handheld's: a service may take a while over a long file. `earlyMostMs`: for one that answers before it has it all.
struct Aside {
    uint32_t mostMs=600000,joinMostMs=12000,restMs=10000,beginLeastMs=8000,answerMostMs=180000,earlyMostMs=5000;
    uint32_t left(uint32_t now,uint32_t since) const {const uint32_t gone=now-since;return gone>=mostMs?0:mostMs-gone;}
    bool mayBegin(uint32_t now,uint32_t since) const {return left(now,since)>=beginLeastMs;}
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
    // A body packed for the way (zip_one.h says what goes round it). Begin, feed every byte, end: the packed
    // bytes, which stay the wire's until packFree(). A wire with no compressor says false to begin and the
    // body goes as it is. `rawBytes` and `crc` are the body's own, for a wire that checks its work.
    virtual bool packBegin(uint32_t rawBytes) {(void)rawBytes;return false;}
    virtual bool packFeed(const uint8_t* bytes,std::size_t count) {(void)bytes;(void)count;return false;}
    virtual bool packEnd(uint32_t rawBytes,uint32_t crc,const uint8_t*& data,uint32_t& bytes) {(void)rawBytes;(void)crc;(void)data;(void)bytes;return false;}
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

class Run {
public:
    // `found`: room for mostFound recordings. `work`: workBytes, the card's buffer and an answer's.
    Run(const char* root,Wire& wire,Found* found,uint8_t* work)
        :root_(root),wire_(wire),found_(found),io_(work),answer_(reinterpret_cast<char*>(work)+ioBytes),body_(answer_+answerBytes) {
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
    // A long recording cut for Wardrift at these limits; upload_plan.h's unless a test says otherwise.
    void limits(uint32_t mostBytes,uint32_t mostRows) {mostBytes_=mostBytes;mostRows_=mostRows;}
    void aside(const Aside& rule) {aside_=rule;}

    // One run: a count of what is due, and with `send` the sending. It returns when it is over.
    void run(bool send) {
        up::Keys keys;View::Ended ended=View::Never;
        unsigned sentFiles=0,left=0;
        if(send) {
            tally_=Tally{};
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
                    const auto over=[&] {return lost_ || cancelled_.load() || !wire_.joined() || wire_.recording();};
                    for(std::size_t i=0;i<foundCount_ && !over();++i) {
                        if(!asked_.chosen(found_[i]))continue;
                        bool begun=false,whole=true;
                        for(const up::Service service:order) {
                            const std::size_t s=static_cast<std::size_t>(service);
                            if(!up::takesPart(service,asked_.named()))continue;
                            if(up::due(service,keys,recordingOf(found_[i]),marked(found_[i].number,found_[i].size))!=up::Due::Yes)continue;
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
    bool spent() {return aside_.left(wire_.ms(),asideSince_)==0;}
    // One turn at the card.
    struct AtCard {Wire& wire;bool in;explicit AtCard(Wire& w):wire(w),in(w.cardEnter()) {} ~AtCard() {if(in)wire.cardLeave();}};
    // With no card to read the marks are not known: nothing is sent on that, since the body could not be read either.
    up::Marks marked(unsigned number,uint32_t size) {AtCard card(wire_);return card.in?marksOf(root_,number,size):up::Marks{};}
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
    // After another mount its number may be another file's: then it is forgotten, not closed.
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
    struct Progress {uint32_t done=0,total=1;uint8_t shown=0;};
    // The page is drawn again for each change: every tenth of the way is enough.
    void moved(Progress& progress,uint32_t by) {
        progress.done+=by;
        const uint8_t percent=static_cast<uint8_t>(100ull*progress.done/progress.total/10*10);
        if(percent!=progress.shown){progress.shown=percent;show([&](View& v){v.percent=percent;});}
    }
    bool writeFile(unsigned number,uint32_t begin,uint32_t end,Progress& progress) {
        for(uint32_t at=begin;at<end;) {
            const int n=readAt(number,at,io_,std::min<uint32_t>(ioBytes,end-at));
            if(n<=0 || cancelled_.load() || !put(io_,static_cast<std::size_t>(n)))return false;
            at+=static_cast<uint32_t>(n);moved(progress,static_cast<uint32_t>(n));
        }
        return true;
    }
    struct Packed {const uint8_t* data=nullptr;zip::Contents is;};
    // False when the wire has no compressor or no room, or it would not pay: the recording then goes as it is.
    bool pack(unsigned number,uint32_t headEnd,uint32_t begin,uint32_t end,Packed& packed) {
        const uint32_t total=headEnd+(end-begin);
        if(!wire_.packBegin(total))return false;
        show([](View& v){v.phase=View::Packing;v.percent=0;});
        Progress progress{0,total?total:1};bool ok=true;
        const struct {uint32_t from,to;} pieces[]={{0,headEnd},{begin,end}};
        for(const auto& piece:pieces)for(uint32_t at=piece.from;ok && at<piece.to;) {
            const int n=readAt(number,at,io_,std::min<uint32_t>(ioBytes,piece.to-at));
            ok=n>0 && !cancelled_.load() && wire_.packFeed(io_,static_cast<std::size_t>(n));
            if(!ok)break;
            packed.is.crc=zip::crc32(packed.is.crc,io_,static_cast<std::size_t>(n));
            packed.is.rawBytes+=static_cast<uint32_t>(n);at+=static_cast<uint32_t>(n);moved(progress,static_cast<uint32_t>(n));
        }
        ok=ok && packed.is.rawBytes==total && wire_.packEnd(packed.is.rawBytes,packed.is.crc,packed.data,packed.is.packedBytes) &&
           packed.data && packed.is.packedBytes<packed.is.rawBytes;
        if(!ok){wire_.packFree();packed=Packed{};}
        return ok;
    }
    bool writePacked(const Packed& packed,Progress& progress) {
        for(uint32_t at=0;at<packed.is.packedBytes;) {
            const uint32_t n=std::min<uint32_t>(ioBytes,packed.is.packedBytes-at);
            if(cancelled_.load() || !put(packed.data+at,n))return false;
            at+=n;moved(progress,n);
        }
        return true;
    }
    // One request and its answer. The body is the request's `before`, the file from 0 to `headEnd`, the file
    // from `begin` to `end` (or, with `packed`, those bytes instead of both), and the request's `after`.
    // Returns the HTTP status, or 0 if the connection failed; what was read of the answer's body is in body_.
    int exchange(up::Request& request,unsigned number,uint32_t headEnd,uint32_t begin,uint32_t end,const Packed* packed) {
        body_[0]=0;++tally_.tries;++each_->tries;cut_=broke_=false;
        if(!wire_.open(request.host,aside_.left(wire_.ms(),asideSince_))){if(spent())cut_=true;request.wipe();wire_.close();return 0;}
        ++each_->opened;
        int status=0;
        Progress progress{0,packed?packed->is.packedBytes:headEnd+(end-begin)};
        if(!progress.total)progress.total=1;
        bool sent=put(request.head,request.headBytes);
        request.wipe();                                         // The head carries the key: gone as soon as it is sent.
        sent=sent && put(request.before,request.beforeBytes) &&
             (packed?writePacked(*packed,progress):writeFile(number,0,headEnd,progress) && writeFile(number,begin,end,progress)) &&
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
    up::Verdict later() {++tally_.later;return up::Verdict::Later;}
    // One recording to one service. Returns the worst verdict of its parts.
    up::Verdict sendOne(up::Service service,const up::Keys& keys,const Found& file) {
        // Where the opening lines end, and for Wardrift where each body's rows begin and end.
        up::Cutter::Part parts[up::maxParts];unsigned count=0;uint32_t headerBytes=0;
        // WiGLE and WDG Wars take any size here in one piece; Wardrift one body's worth. Such a file is not
        // read through to find its rows: its two ends say where they begin and end.
        if(service!=up::Service::Wardrift || up::onePart(file.size,mostBytes_,mostRows_)) {
            const uint32_t edge=std::min<uint32_t>(up::edgeBytes,file.size);
            int n=readAt(file.number,0,io_,edge);
            if(n<=0)return later();
            headerBytes=up::headerEnd(io_,static_cast<std::size_t>(n));
            n=readAt(file.number,file.size-edge,io_,edge);
            if(n<=0)return later();
            const uint32_t end=up::lastRowEnd(io_,static_cast<std::size_t>(n),file.size-edge);
            if(!headerBytes || end<=headerBytes)return later();   // No whole row: nothing to send.
            parts[count].begin=headerBytes;parts[count].end=end;++count;
        } else {
            bool fits=true;up::Cutter cutter(mostBytes_,mostRows_);
            for(uint32_t at=0;at<file.size;) {
                const int n=readAt(file.number,at,io_,ioBytes);
                if(n<=0 || cancelled_.load())return later();
                for(int i=0;i<n;++i)if(cutter.feed(io_[i])){if(count<up::maxParts)parts[count++]=cutter.part();else fits=false;}
                at+=static_cast<uint32_t>(n);
            }
            if(cutter.finish()){if(count<up::maxParts)parts[count++]=cutter.part();else fits=false;}
            headerBytes=cutter.headerBytes();
            if(!count || !fits || cutter.tooLong())return later();   // No whole row, or it cannot be cut to fit.
        }
        // Whole rows only, for every service: a last row cut short by power-off is left out.
        const up::Marks marks=marked(file.number,file.size);
        up::Verdict worst=up::Verdict::Sent;
        for(unsigned part=1;part<=count;++part) {
            if(marks.partSent(service,file.size,part,count))continue;
            if(cancelled_.load())return later();
            const up::Cutter::Part rows=parts[part-1];
            const uint32_t sendBytes=headerBytes+(rows.end-rows.begin);
            // The name the service is given: the handheld's for the same drive, so the same drive sent from
            // either board is the same file to a service.
            char sendAs[48];const unsigned shown=file.number%static_cast<unsigned>(folders::firstFolderId);
            if(count>1)std::snprintf(sendAs,sizeof sendAs,"lookout_wardrive_%03u_part%u.csv",shown,part);
            else std::snprintf(sendAs,sizeof sendAs,"lookout_wardrive_%03u.csv",shown);
            up::Verdict verdict=up::Verdict::Again;int status=0;unsigned tries=0;
            // WiGLE is the far one and says it takes a zip. The others do not say so.
            Packed packed;const bool asZip=service==up::Service::Wigle && pack(file.number,headerBytes,rows.begin,rows.end,packed);
            struct LetGo {Wire& wire;bool held;~LetGo(){if(held)wire.packFree();}} letGo{wire_,asZip};
            if(cancelled_.load())return later();
            while(verdict==up::Verdict::Again) {
                up::Request request=service==up::Service::Wardrift?up::wardriftRequest(keys,sendAs,sendBytes):
                                    service==up::Service::WdgWars?up::wdgwarsRequest(keys,sendAs,sendBytes):
                                    asZip?up::wigleRequest(keys,sendAs,packed.is.packedBytes,&packed.is):up::wigleRequest(keys,sendAs,sendBytes);
                if(!request.ok()){request.wipe();return later();}
                show([](View& v){v.phase=View::Moving;v.percent=0;});
                const uint32_t since=wire_.ms();
                status=exchange(request,file.number,headerBytes,rows.begin,rows.end,asZip?&packed:nullptr);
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
    Asked asked_{};bool carded_=false;int openDrive_=-1;
    std::atomic<bool> cancelled_{false};std::atomic<uint32_t> revision_{0};
    View view_{};Tally tally_{};
    Aside aside_{};uint32_t asideSince_=0;bool inSpell_=false,lost_=false,cut_=false,broke_=false;Tally::Each* each_=&tally_.each[0];
    int file_=-1;unsigned fileNumber_=0;uint32_t fileAt_=0,fileCard_=0;
    uint32_t mostBytes_=up::bodyMostBytes,mostRows_=up::bodyMostRows;
};
} // namespace lookout::manager::sending
