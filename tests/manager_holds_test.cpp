// What the card holds, read as the 4.3" board reads it (src/manager_holds.h), on the desk: a made-up card in
// a folder under build/, the files written here as tools/card_pack.py would put them, and read back by the
// code the board reads its own with. Then when it looks: once a card, a file a turn, again when asked or
// when another card is in, and at once when there is none. Made-up files, builds and counts only.
#include "manager_holds.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/resource.h>
#include <vector>
namespace ch=lookout::cardholds;
namespace holds=lookout::manager::holds;
namespace {
const char* card="build/manager-holds/card";
std::string at(const char* name) {return std::string(card)+name;}
void write(const char* name,const std::string& bytes) {
    std::FILE* f=std::fopen(at(name).c_str(),"wb");assert(f);
    assert(std::fwrite(bytes.data(),1,bytes.size(),f)==bytes.size());std::fclose(f);
}
void gone(const char* name) {std::remove(at(name).c_str());}
// The makers' names: the four letters, how many prefixes, and that many of 46 bytes each.
std::string names(uint32_t prefixes,std::size_t extra=0) {
    std::string bytes="LOV1";
    for(unsigned i=0;i<4;++i)bytes+=static_cast<char>(prefixes>>(8*i));
    bytes.append(static_cast<std::size_t>(prefixes)*46+extra,'\0');
    return bytes;
}
std::string description(unsigned board,unsigned build,unsigned long size) {
    char text[400];
    std::snprintf(text,sizeof text,"lookout_node_update=1\nboard=%u\nbuild=%u\nsize=%lu\nsha256=%064d\nsignature=%0128d\n",board,build,size,0,0);
    return text;
}
}
int main() {
    assert(!std::system("rm -rf build/manager-holds && mkdir -p build/manager-holds/card"));
    char text[holds::descriptionRoom];int error=0;
    {   // An empty card: nothing of any of it, and nothing wrong.
        auto n=holds::readNames(card,&error);assert(n.state==ch::File::None && !error);
        for(uint8_t b=1;b<=ch::boards;++b){auto i=holds::readImage(card,b,text,sizeof text,&error);assert(i.state==ch::File::None && !i.build && !error);}
    }
    {   // The names file: as long as its count says, cut short, run on, and another file under its name.
        write("/vendors.bin",names(1200));
        auto n=holds::readNames(card,&error);assert(n.state==ch::File::There && n.prefixes==1200 && !error);
        write("/vendors.bin",names(1200,1));assert(holds::readNames(card).state==ch::File::BadFile);
        write("/vendors.bin",names(1200).substr(0,8+1199*46));assert(holds::readNames(card).state==ch::File::BadFile);
        write("/vendors.bin","LOV");assert(holds::readNames(card).state==ch::File::BadFile);
        write("/vendors.bin","");assert(holds::readNames(card).state==ch::File::BadFile);
        write("/vendors.bin",std::string(8+3*46,'x'));assert(holds::readNames(card).state==ch::File::BadFile);
        write("/vendors.bin",names(3));assert(holds::readNames(card).prefixes==3);
    }
    {   // A node's image: its description and an image of the size it names beside it.
        write("/lookout_node_1.upd",description(1,25,5000));
        auto i=holds::readImage(card,1,text,sizeof text,&error);
        assert(i.state==ch::File::NotTheSame && i.build==25 && !error);                // The description alone.
        write("/lookout_node_1.bin",std::string(4999,'i'));
        assert(holds::readImage(card,1,text,sizeof text).state==ch::File::NotTheSame);  // An image of another size.
        write("/lookout_node_1.bin",std::string(5000,'i'));
        i=holds::readImage(card,1,text,sizeof text);assert(i.state==ch::File::There && i.build==25);
        // Another kind's description under this kind's name, words that are no description, and a file too long to be one.
        write("/lookout_node_2.upd",description(1,25,5000));write("/lookout_node_2.bin",std::string(5000,'i'));
        assert(holds::readImage(card,2,text,sizeof text).state==ch::File::BadFile);
        write("/lookout_node_2.upd","not a description\n");assert(holds::readImage(card,2,text,sizeof text).state==ch::File::BadFile);
        write("/lookout_node_2.upd",description(2,24,5000)+std::string(holds::descriptionRoom,'\n'));
        assert(holds::readImage(card,2,text,sizeof text).state==ch::File::BadFile);
        write("/lookout_node_2.upd",description(2,24,5000));
        i=holds::readImage(card,2,text,sizeof text);assert(i.state==ch::File::There && i.build==24);
        // The 4.3" board's own kind has nothing on this card; an image with no description is no image.
        write("/lookout_node_3.bin",std::string(100,'i'));
        assert(holds::readImage(card,3,text,sizeof text).state==ch::File::None);
        // A folder where a file should be reads as a bad file, and no room for a description is said, not read into.
        assert(!std::system("mkdir -p build/manager-holds/odd/vendors.bin build/manager-holds/odd/lookout_node_1.upd"));
        assert(holds::readNames("build/manager-holds/odd").state==ch::File::BadFile);
        assert(holds::readImage("build/manager-holds/odd",1,text,sizeof text).state==ch::File::BadFile);
        assert(holds::readImage(card,1,nullptr,0).state==ch::File::BadFile);
        // A card's path too long to be one.
        const std::string deep(holds::pathRoom,'d');
        assert(holds::readNames(deep.c_str()).state==ch::File::BadFile && holds::readImage(deep.c_str(),1,text,sizeof text).state==ch::File::BadFile);
    }
    {   // No more files can be open just now: not looked at, which is not the same as none or a bad file.
        rlimit was{};assert(!getrlimit(RLIMIT_NOFILE,&was));
        rlimit few=was;few.rlim_cur=64;assert(!setrlimit(RLIMIT_NOFILE,&few));
        std::vector<int> held;
        for(;;){const int f=::open("/dev/null",O_RDONLY);if(f<0)break;held.push_back(f);}
        assert(!held.empty() && held.size()<64);
        error=0;auto n=holds::readNames(card,&error);assert(n.state==ch::File::Unknown && error==EMFILE);
        error=0;auto i=holds::readImage(card,1,text,sizeof text,&error);assert(i.state==ch::File::Unknown && error==EMFILE);
        for(const int f:held)::close(f);
        assert(!setrlimit(RLIMIT_NOFILE,&was));
        error=0;assert(holds::readNames(card,&error).state==ch::File::There && holds::readImage(card,1,text,sizeof text,&error).state==ch::File::There && !error);
        assert(holds::refusedOpen(ENOENT,&error)==ch::File::None && !error);
        assert(holds::refusedOpen(ENFILE,&error)==ch::File::Unknown && error==ENFILE && holds::refusedOpen(ENOMEM,&error)==ch::File::Unknown);
        assert(holds::refusedOpen(EIO,&error)==ch::File::BadFile && error==EIO);
    }
    {   // A file that could not be looked at is asked for again, a pause between, and after eight times left so.
        holds::Look look;std::vector<int> asked;unsigned refuse=2;
        const auto names=[&]{asked.push_back(0);if(refuse){--refuse;return ch::Names{};}return ch::Names{ch::File::There,3};};
        const auto image=[&](uint8_t board){asked.push_back(board);return board==2?ch::Image{}:ch::Image{ch::File::There,25};};
        assert(look.step(true,1,0,0,names,image));
        uint32_t at=0;bool told=false;
        while(!told && at<10000){at+=250;told=look.step(true,1,0,at,names,image);}
        assert(told && look.whole());
        assert(asked==std::vector<int>({0,0,0,1,2,2,2,2,2,2,2,2,3}));
        assert(look.found().names.state==ch::File::There && look.found().image[0].state==ch::File::There);
        assert(look.found().image[1].state==ch::File::Unknown && look.found().image[2].state==ch::File::There);
        assert(look.again()==2+7 && look.tookMs()==13*250);
        // A new look begins the count again.
        refuse=1;asked.clear();
        assert(look.step(true,1,1,at+=250,names,image));
        told=false;while(!told && at<30000){at+=250;told=look.step(true,1,1,at,names,image);}
        assert(told && asked.size()==2+1+8+1);
    }
    {   // When it looks. One file a turn and a quarter of a second between, by the reads it asks for.
        holds::Look look;std::vector<int> asked;
        const auto names=[&]{asked.push_back(0);return holds::readNames(card);};
        const auto image=[&](uint8_t board){asked.push_back(board);return holds::readImage(card,board,text,sizeof text);};
        // No card: said at once, and once.
        assert(look.step(false,0,0,1000,names,image) && look.found().looked && !look.found().card && asked.empty());
        assert(!look.step(false,0,0,1100,names,image) && !look.whole());
        // A card: first that there is one and nothing is read yet, which the pages show as CHECKING.
        assert(look.step(true,1,0,2000,names,image) && look.found().looked && look.found().card && asked.empty());
        assert(look.found().names.state==ch::File::Unknown && look.found().image[0].state==ch::File::Unknown);
        assert(!look.step(true,1,0,2100,names,image) && asked.empty());                 // Not yet a quarter of a second.
        assert(!look.step(true,1,0,2250,names,image) && asked==std::vector<int>({0}));
        assert(!look.step(true,1,0,2260,names,image) && asked.size()==1);               // One file a turn, and the pause again.
        assert(!look.step(true,1,0,2500,names,image) && asked==std::vector<int>({0,1}));
        assert(look.found().names.state==ch::File::Unknown);                            // Nothing told until the whole is read.
        assert(!look.step(true,1,0,2750,names,image) && asked==std::vector<int>({0,1,2}));
        assert(look.step(true,1,0,3000,names,image) && asked==std::vector<int>({0,1,2,3}) && look.whole());
        const ch::Holds whole=look.found();
        assert(whole.looked && whole.card && whole.names.state==ch::File::There && whole.names.prefixes==3);
        assert(whole.image[0].state==ch::File::There && whole.image[0].build==25 && whole.image[1].build==24 && whole.image[2].state==ch::File::None && whole.newest()==25);
        assert(look.looks()==1 && look.tookMs()==1000);
        // Looked at once for each card: nothing more is read, however long it stays in.
        for(uint32_t at=3250;at<60000;at+=250)assert(!look.step(true,1,0,at,names,image));
        assert(asked.size()==4);
        // Asked again (a file was sent to the card's top folder): CHECKING, then the whole again with what is there now.
        write("/lookout_node_3.upd",description(3,7,100));
        assert(look.step(true,1,1,60000,names,image) && look.found().names.state==ch::File::Unknown && !look.whole());
        for(uint32_t at=60250;at<61000;at+=250)assert(!look.step(true,1,1,at,names,image));
        assert(look.step(true,1,1,61000,names,image) && look.found().image[2].state==ch::File::There && look.found().image[2].build==7 && look.looks()==2);
        // The card pulled: said at once. Another put in: looked at anew, and what it has not is not carried over.
        assert(look.step(false,1,1,62000,names,image) && !look.found().card && look.found().looked && look.found().newest()==0);
        gone("/vendors.bin");gone("/lookout_node_1.upd");
        assert(look.step(true,2,1,70000,names,image) && look.found().card);
        uint32_t at=70000;bool told=false;
        while(!told && at<72000){at+=250;told=look.step(true,2,1,at,names,image);}
        assert(told && look.whole() && look.found().names.state==ch::File::None && look.found().image[0].state==ch::File::None && look.found().image[1].build==24 && look.found().newest()==24);
        // The card goes while it is being looked at: no card, and the half look is told to nobody.
        assert(look.step(true,3,1,80000,names,image) && !look.step(true,3,1,80250,names,image));
        assert(look.step(false,3,1,80300,names,image) && !look.found().card && !look.whole());
        assert(look.looks()==3);
    }
    {   // The pages' words for what was found, as the handheld's pages have them (card_holds.h): ABOUT's
        // lines and what NODE UPDATE sets beside the nodes' builds.
        ch::Holds h;h.looked=h.card=true;h.names={ch::File::There,3};h.image[0]={ch::File::There,25};h.image[1]={ch::File::NotTheSame,24};h.image[2]={ch::File::None,0};
        char line[24];
        ch::namesText(line,sizeof line,h);assert(!std::strcmp(line,"3 PREFIXES"));
        ch::imageText(line,sizeof line,h,0);assert(!std::strcmp(line,"BUILD 25"));
        ch::imageText(line,sizeof line,h,1);assert(!std::strcmp(line,"NOT THE SAME"));
        assert(ch::shown(h,0) && ch::shown(h,1) && !ch::shown(h,2));
        ch::Holds none;none.looked=true;
        ch::namesText(line,sizeof line,none);assert(!std::strcmp(line,"NO CARD"));
    }
    std::puts("manager holds: the card's names file and node images read from a made-up card, and when it looks: pass");
}
