#pragma once
// What the card holds that no flasher wrote, on a board whose card is a folder of files (the 4.3" board's is
// mounted at /card; at the desk, a made-up card in a folder): the handheld's small reads (card_holds.h, and
// firmware/ws_c5_35/src/card_holds_run.h, which does them on the handheld), for ABOUT and for NODE UPDATE
// before START.
//   The makers' names: the file's first eight bytes and its length.
//   Each kind of node's image: its description, of a few hundred bytes, and the length of the image beside it.
// No file is read through. Whether an image is the one described, and whose signature it carries, is found
// when an update is started (manager_update.h); nothing here says an image is good.
//
// And when to look (Look), as the handheld does: once for each time a card is mounted and each time it is
// asked again, a file a turn with a pause between, so that whoever shares the card with these reads never
// waits on more than one small one. No card says so at once.
//
// What a file is said to be: one the card has no name for is NONE. One that could not be opened because no
// more files can be open just now, or for want of memory, is not looked at, and Look asks for it again at
// its next turns before it goes on without it (the pages then say CHECKING of it, as the handheld's do of a
// description it had no memory for). One that will not open or read for any other reason is BAD FILE. The
// reason is kept as a number for the cable.
// No clock, no radio, no page. One caller: whoever may touch the card.
#include "card_holds.h"
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
namespace lookout::manager::holds {
inline constexpr std::size_t pathRoom=96;
inline constexpr std::size_t descriptionRoom=1024;        // As the update itself allows a description.
inline constexpr char namesFile[]="/vendors.bin";
// What an open that failed says of the file. `error` is given the system's number unless there is no such file.
inline cardholds::File refusedOpen(int number,int* error) {
    if(number==ENOENT)return cardholds::File::None;
    if(error)*error=number;
    return number==ENFILE || number==EMFILE || number==ENOMEM?cardholds::File::Unknown:cardholds::File::BadFile;
}

// The makers' names under `root`. `error`: the system's number for a file that is there and would not read.
inline cardholds::Names readNames(const char* root,int* error=nullptr) {
    using cardholds::File;
    char path[pathRoom];
    if(std::snprintf(path,sizeof path,"%s%s",root,namesFile)>=static_cast<int>(sizeof path))return {File::BadFile,0};
    const int file=::open(path,O_RDONLY);
    if(file<0)return {refusedOpen(errno,error),0};
    uint8_t head[8];std::size_t got=0;
    while(got<sizeof head) {
        const ssize_t n=::read(file,head+got,sizeof head-got);
        if(n<0 && error)*error=errno;
        if(n<=0)break;
        got+=static_cast<std::size_t>(n);
    }
    struct stat facts{};
    const bool sized=fstat(file,&facts)==0;
    if(!sized && error)*error=errno;
    ::close(file);
    if(!sized)return {File::BadFile,0};
    return cardholds::readNames(head,got,static_cast<uint64_t>(facts.st_size));
}
// One kind of node's image under `root`, by its description and the length of the image beside it. `text`
// is room for the description, `descriptionRoom` of it.
inline cardholds::Image readImage(const char* root,uint8_t board,char* text,std::size_t room,int* error=nullptr) {
    using cardholds::File;
    char name[40],path[pathRoom];
    nodeupdate::descriptionPath(name,sizeof name,board);
    if(!text || std::snprintf(path,sizeof path,"%s%s",root,name)>=static_cast<int>(sizeof path))return {File::BadFile,0};
    const int file=::open(path,O_RDONLY);
    if(file<0)return {refusedOpen(errno,error),0};
    struct stat facts{};
    if(fstat(file,&facts)!=0){if(error)*error=errno;::close(file);return {File::BadFile,0};}
    if(static_cast<uint64_t>(facts.st_size)>room){::close(file);return {File::BadFile,0};}      // Longer than a description is: not one.
    std::size_t got=0;
    while(got<room) {
        const ssize_t n=::read(file,text+got,room-got);
        if(n<0 && error)*error=errno;
        if(n<=0)break;
        got+=static_cast<std::size_t>(n);
    }
    ::close(file);
    nodeupdate::imagePath(name,sizeof name,board);
    struct stat image{};
    const bool there=std::snprintf(path,sizeof path,"%s%s",root,name)<static_cast<int>(sizeof path) && stat(path,&image)==0 && S_ISREG(image.st_mode);
    return cardholds::readImage(board,text,got,there,there?static_cast<uint64_t>(image.st_size):0);
}

class Look {
public:
    static constexpr uint32_t pauseMs=250;                   // Between two files, as on the handheld.
    static constexpr unsigned triesMost=8;                   // A file that could not be looked at is asked for this many times, a pause between.
    // One turn. `card`: a card is in and may be read now. `generation`: which mounting of a card this is.
    // `asked`: how many times a new look has been asked for (the card's top folder was written by something
    // other than a hand at a reader). `names()` reads the names file, `image(board)` one kind of node's.
    // True when what is found has changed and is to be told: no card; a card and nothing read yet (the pages
    // say CHECKING); and every file looked at.
    template<class Names,class Image> bool step(bool card,uint32_t generation,uint32_t asked,uint32_t nowMs,Names&& names,Image&& image) {
        if(!card) {
            if(state_==NoCard)return false;
            state_=NoCard;found_=cardholds::Holds{};found_.looked=true;
            return true;
        }
        if(state_==Idle || state_==NoCard || generation!=card_ || asked!=asked_) {
            card_=generation;asked_=asked;state_=NamesNext;tries_=0;turnMs_=beganMs_=nowMs;
            now_=cardholds::Holds{};now_.looked=now_.card=true;
            found_=now_;
            return true;
        }
        if(state_>=Done || nowMs-turnMs_<pauseMs)return false;
        turnMs_=nowMs;
        cardholds::File read;
        if(state_==NamesNext)read=(now_.names=names()).state;
        else read=(now_.image[state_-NamesNext-1]=image(static_cast<uint8_t>(state_-NamesNext))).state;
        if(read==cardholds::File::Unknown && ++tries_<triesMost){++again_;return false;}   // Not looked at: this one again at the next turn.
        tries_=0;
        if(++state_<Done)return false;
        found_=now_;tookMs_=nowMs-beganMs_;++looks_;
        return true;
    }
    const cardholds::Holds& found() const {return found_;}    // What to tell the pages.
    bool whole() const {return state_==Done;}                // Every file of the card that is in has been looked at.
    uint32_t looks() const {return looks_;}                  // Whole looks, since a start.
    uint32_t tookMs() const {return tookMs_;}                // The last whole look, its pauses with it.
    uint32_t again() const {return again_;}                  // Turns that asked again for a file not looked at, since a start.
private:
    enum : uint8_t {Idle=0,NamesNext=1,Done=NamesNext+1+cardholds::boards,NoCard};
    uint8_t state_=Idle,tries_=0;uint32_t card_=0,asked_=0,turnMs_=0,beganMs_=0,tookMs_=0,looks_=0,again_=0;
    cardholds::Holds now_,found_;
};
}
