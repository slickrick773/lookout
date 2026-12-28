// The 4.3" board's own image fetched from the release page (src/manager_ota_fetch.h), at the desk: where the
// two files are, what is asked, an answer's first lines, and which answers that send the board elsewhere are
// followed. No network and no name looked up: every answer here is made up, and the hosts are names under
// .invalid and .example, which are nobody's.
#include "manager_ota_fetch.h"
#include <cassert>
#include <cstdio>
#include <string>
using namespace lookout::manager::ota;
using namespace lookout::manager::ota::fetch;
namespace {
Head head(const std::string& text,HeadRead want=HeadRead::Good) {Head h;const HeadRead got=parseHead(text.data(),text.size(),h);assert(got==want);(void)got;(void)want;return h;}
}
int main() {
    // ---- The address is the public project's newest release, whichever that is, and well formed.
    {
        Address a;assert(parseAddress(releaseAddress,a));
        const std::string host=a.host;
        assert(host=="github.com" && std::string(a.path)=="/slickrick773/lookout/releases/latest/download/");
        Address upd,bin;
        assert(fileAddress(releaseAddress,boardManager43,true,upd) && fileAddress(releaseAddress,boardManager43,false,bin));
        assert(std::string(upd.host)==host && std::string(upd.path)=="/slickrick773/lookout/releases/latest/download/lookout_board_1.upd");
        assert(std::string(bin.path)=="/slickrick773/lookout/releases/latest/download/lookout_board_1.bin");
        assert(fileAddress(releaseAddress,boardHandheld35,true,upd) && std::string(upd.path)=="/slickrick773/lookout/releases/latest/download/lookout_board_2.upd");   // The handheld's own.
        assert(!fileAddress("https://files.example/lookout",boardManager43,true,upd));     // A folder ends in a stroke.
        assert(!fileAddress("",boardManager43,true,upd));
    }
    // ---- An address: https, a name, a path. Nothing else.
    {
        Address a;
        assert(parseAddress("https://Files.Example/a/b.bin?x=1&y=2#top",a) && std::string(a.host)=="files.example" && std::string(a.path)=="/a/b.bin?x=1&y=2");
        assert(parseAddress("https://files.example",a) && std::string(a.path)=="/");
        assert(parseAddress("https://files.example?x=1",a) && std::string(a.path)=="/?x=1");
        for(const char* bad:{"http://files.example/a","ftp://files.example/a","//files.example/a","files.example/a","https:///a","https://files.example:8443/a",
                             "https://someone@files.example/a","https://someone:word@files.example/a","https://localhost/a","https://192.168.1.1/a","https://.example/a",
                             "https://files.example./a","https://-files.example/a","https://files_x.example/a","https://files.example/a b","https://files.example/a\r\nHost: other.example",
                             "https://files.example/a\tb",""})
            assert(!parseAddress(bad,a));
        std::string longHost="https://"+std::string(hostRoom,'a')+".example/a";assert(!parseAddress(longHost.c_str(),a));
        std::string longPath="https://files.example/"+std::string(pathRoom,'a');assert(!parseAddress(longPath.c_str(),a));
        std::string fits="https://files.example/"+std::string(pathRoom-2,'a');assert(parseAddress(fits.c_str(),a) && std::strlen(a.path)==pathRoom-1);
    }
    // ---- What is asked: one file, nothing of the board, and the connection closed after.
    {
        Address a;assert(parseAddress("https://files.example/x/lookout_board_1.upd?token=abc",a));
        char out[requestRoom];const std::size_t n=request(a,out,sizeof out);
        assert(n && std::string(out,n)=="GET /x/lookout_board_1.upd?token=abc HTTP/1.1\r\nHost: files.example\r\nUser-Agent: lookout\r\nAccept: */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n");
        char small[40];assert(request(a,small,sizeof small)==0);
        // The longest address there can be still fits what is asked.
        std::string longest="https://"+std::string(hostRoom-9,'h')+".example/"+std::string(pathRoom-2,'p');
        assert(parseAddress(longest.c_str(),a) && request(a,out,sizeof out));
    }
    // ---- An answer's first lines.
    {
        const std::string ok="HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\ncontent-length: 2653904\r\nConnection: close\r\n\r\nBODY";
        Head h=head(ok);
        assert(h.status==200 && h.lengthSaid && h.length==2653904 && !h.inPieces && !h.packed && ok.substr(h.bodyAt)=="BODY" && !h.location[0]);
        // Not whole yet: more is asked for, a byte at a time, until the blank line.
        for(std::size_t cut=0;cut+4<ok.size();++cut){Head part;assert(parseHead(ok.data(),cut,part)==HeadRead::More);}
        h=head("HTTP/1.1 302 Found\r\nLocation:   https://store.example/a/b?sig=1%2F2  \r\nContent-Length: 0\r\n\r\n");
        assert(h.status==302 && std::string(h.location)=="https://store.example/a/b?sig=1%2F2" && h.lengthSaid && h.length==0);
        h=head("HTTP/1.0 404 Not Found\r\n\r\n");assert(h.status==404 && !h.lengthSaid);
        h=head("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n");assert(h.inPieces && !h.lengthSaid);
        h=head("HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\nContent-Length: 10\r\n\r\n");assert(h.packed);
        h=head("HTTP/1.1 200 OK\r\nContent-Encoding: identity\r\nContent-Length: 10\r\n\r\n");assert(!h.packed);
        // Not an answer: another protocol, no status, a length that is no number or said twice, a line with no colon,
        // a place to go that is too long, and first lines that never end.
        for(const char* bad:{"HTTP/2 200\r\n\r\n","SSH-2.0-x\r\n\r\n\r\n\r\n","HTTP/1.1 OK 200\r\n\r\n","HTTP/1.1 20\r\n\r\n","HTTP/1.1 200 OK\r\nContent-Length: ten\r\n\r\n",
                             "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nContent-Length: 6\r\n\r\n","HTTP/1.1 200 OK\r\nContent-Length: -5\r\n\r\n",
                             "HTTP/1.1 200 OK\r\nContent-Length: 99999999999\r\n\r\n","HTTP/1.1 200 OK\r\nno colon here\r\n\r\n"})
            head(bad,HeadRead::Bad);
        head("HTTP/1.1 302 Found\r\nLocation: https://store.example/"+std::string(hostRoom+pathRoom,'a')+"\r\n\r\n",HeadRead::Bad);
        {std::string endless="HTTP/1.1 200 OK\r\n";while(endless.size()<headMost)endless+="X-Filler: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n";
         Head part;assert(parseHead(endless.data(),headMost-1,part)==HeadRead::More && parseHead(endless.data(),headMost,part)==HeadRead::Bad);}
    }
    // ---- An answer as the release address gives it: a turn elsewhere among 5.7 KB of first lines, one of them 4.2 KB, taken in as it comes.
    {
        const std::string place="https://store.example/"+std::string(860,'p');
        const std::string text="HTTP/1.1 302 Found\r\nServer: x\r\nContent-Security-Policy: "+std::string(4180,'c')+"\r\nX-Other: "+std::string(520,'o')+"\r\nLocation: "+place+"\r\nContent-Length: 0\r\n\r\n";
        assert(text.size()>5600 && text.size()<headMost);
        for(std::size_t have=1;have<text.size();have+=97){Head part;assert(parseHead(text.data(),have,part)==HeadRead::More);}
        const Head h=head(text);assert(h.status==302 && place==h.location && h.bodyAt==text.size());
    }
    // ---- What follows from an answer.
    {
        const auto ask=[](const char* text){Head h;const bool ok=parseHead(text,std::strlen(text),h)==HeadRead::Good;assert(ok);(void)ok;return h;};
        Address at;Turns turns;
        // The file: its length said, within what is wanted, not in pieces, not packed.
        assert(parseAddress("https://files.example/a",at));
        assert(after(ask("HTTP/1.1 200 OK\r\nContent-Length: 300\r\n\r\n"),at,turns,1,1023)==Next::Body);
        assert(after(ask("HTTP/1.1 200 OK\r\nContent-Length: 1023\r\n\r\n"),at,turns,1,1023)==Next::Body);
        assert(after(ask("HTTP/1.1 200 OK\r\nContent-Length: 1024\r\n\r\n"),at,turns,1,1023)==Next::Fail);   // Longer than a description.
        assert(after(ask("HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n"),at,turns,1,1023)==Next::Fail);
        assert(after(ask("HTTP/1.1 200 OK\r\n\r\n"),at,turns,1,1023)==Next::Fail);                           // No length: its end is not known.
        assert(after(ask("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"),at,turns,1,1023)==Next::Fail);
        assert(after(ask("HTTP/1.1 200 OK\r\nContent-Length: 300\r\nContent-Encoding: gzip\r\n\r\n"),at,turns,1,1023)==Next::Fail);
        // An image is taken only at the very size its signed description says.
        assert(after(ask("HTTP/1.1 200 OK\r\nContent-Length: 2653904\r\n\r\n"),at,turns,2653904,2653904)==Next::Body);
        assert(after(ask("HTTP/1.1 200 OK\r\nContent-Length: 2653905\r\n\r\n"),at,turns,2653904,2653904)==Next::Fail);
        assert(after(ask("HTTP/1.1 200 OK\r\nContent-Length: 2653903\r\n\r\n"),at,turns,2653904,2653904)==Next::Fail);
        for(const char* no:{"HTTP/1.1 404 Not Found\r\n\r\n","HTTP/1.1 500 Oops\r\n\r\n","HTTP/1.1 206 Partial Content\r\nContent-Length: 300\r\n\r\n","HTTP/1.1 304 Not Modified\r\n\r\n",
                            "HTTP/1.1 302 Found\r\n\r\n"})
            assert(after(ask(no),at,turns,1,1023)==Next::Fail);
        assert(turns.turns==0 && turns.hosts==0 && std::string(at.host)=="files.example");

        // As a release page answers: the same host with another path, then the host that holds the file, then the file.
        assert(after(ask("HTTP/1.1 302 Found\r\nLocation: /lookout/releases/download/v9/lookout_board_1.bin\r\n\r\n"),at,turns,1,9)==Next::Turn);
        assert(std::string(at.host)=="files.example" && std::string(at.path)=="/lookout/releases/download/v9/lookout_board_1.bin" && turns.turns==1 && turns.hosts==0);
        assert(after(ask("HTTP/1.1 302 Found\r\nLocation: https://store.example/held/abc?sig=xyz\r\n\r\n"),at,turns,1,9)==Next::Turn);
        assert(std::string(at.host)=="store.example" && std::string(at.path)=="/held/abc?sig=xyz" && turns.turns==2 && turns.hosts==1);
        // A second other host is not followed, and the address stays where it was.
        assert(after(ask("HTTP/1.1 302 Found\r\nLocation: https://third.example/x\r\n\r\n"),at,turns,1,9)==Next::Fail);
        assert(std::string(at.host)=="store.example" && turns.turns==2);
        // On the same host once more is; and then no more of any kind.
        assert(after(ask("HTTP/1.1 307 Temporary Redirect\r\nLocation: https://store.example/held/def\r\n\r\n"),at,turns,1,9)==Next::Turn && turns.turns==3);
        assert(after(ask("HTTP/1.1 301 Moved\r\nLocation: /again\r\n\r\n"),at,turns,1,9)==Next::Fail);
        assert(after(ask("HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\n"),at,turns,1,9)==Next::Body);
        // Never to anything that is not https, nor to a host by another way of writing one.
        for(const char* to:{"http://files.example/a","//other.example/a","ftp://files.example/a","https://files.example:444/a","https://10.0.0.1/a","relative/path","/a b"}) {
            Address here;Turns none;assert(parseAddress("https://files.example/a",here));
            const std::string text=std::string("HTTP/1.1 302 Found\r\nLocation: ")+to+"\r\n\r\n";
            assert(after(ask(text.c_str()),here,none,1,9)==Next::Fail && none.turns==0 && std::string(here.path)=="/a");
        }
        for(const int status:{301,302,303,307,308}) {
            Address here;Turns none;assert(parseAddress("https://files.example/a",here));
            char text[96];std::snprintf(text,sizeof text,"HTTP/1.1 %d Elsewhere\r\nLocation: /b#part\r\n\r\n",status);
            assert(after(ask(text),here,none,1,9)==Next::Turn && std::string(here.path)=="/b");
        }
    }
    // ---- The rules beside it: a description in hand is checked as the card's is, short of the image; an image that
    // was fetched is kept without a card; and the cable has a word for the look online.
    {
        const std::string text="lookout_board_update=1\nboard=1\nversion=0.4.0\ncommit=0A1B2C3\nsize=6000\nsha256="+std::string(64,'a')+"\nsignature="+std::string(128,'b')+"\n";
        Image image;unsigned asked=0;
        const auto yes=[&](const Image&){++asked;return true;};const auto no=[&](const Image&){++asked;return false;};
        assert(described(boardManager43,6000,true,text.data(),static_cast<int>(text.size()),yes,image)==Why::None && image.size==6000 && image.stamp.minor==4 && asked==1);
        assert(described(boardManager43,6000,true,text.data(),static_cast<int>(text.size()),no,image)==Why::NotSigned);
        assert(described(boardHandheld35,6000,true,text.data(),static_cast<int>(text.size()),yes,image)==Why::WrongBoard);   // One board's is never the other's.
        asked=0;
        assert(described(boardManager43,6000,true,text.data(),-1,yes,image)==Why::NoImage);
        assert(described(boardManager43,6000,true,text.data(),0,yes,image)==Why::BadFile);
        assert(described(boardManager43,6000,true,text.data(),static_cast<int>(text.size())-9,yes,image)==Why::BadFile);
        assert(described(2,6000,true,text.data(),static_cast<int>(text.size()),yes,image)==Why::WrongBoard);
        assert(described(boardManager43,0,true,text.data(),static_cast<int>(text.size()),yes,image)==Why::NoSlot);
        assert(described(boardManager43,5999,true,text.data(),static_cast<int>(text.size()),yes,image)==Why::TooLarge);
        assert(described(boardManager43,6000,false,text.data(),static_cast<int>(text.size()),yes,image)==Why::NoKey);
        assert(asked==0);                                                                  // The signature is never asked of what failed before it.
        // A look says where it looked, and the offer is of that place.
        Update update;Busy idle;Stamp running;parseStamp("0.3.0-02B441D",running);
        assert(update.source()==Source::Card && update.check(idle,Source::Online) && update.source()==Source::Online);
        update.found(Why::None,image,&running);
        assert(update.state()==Update::State::Offered && update.than()==Than::Later && update.source()==Source::Online);
        update.stop();assert(update.check(idle) && update.source()==Source::Card);
        update.found(Why::NotFetched,image,&running);assert(update.state()==Update::State::Refused && update.why()==Why::NotFetched);
        // On trial: an image from the card is kept with the card in; one that was fetched, without.
        Trial card;card.begin(0,true);assert(card.cardNeeded());
        for(uint32_t now=0;now<Trial::mostMs;now+=1000)assert(card.step(now,true,false,true)==Trial::Do::Wait);
        assert(card.step(Trial::mostMs,true,false,true)==Trial::Do::GoBack);
        Trial fetched;fetched.begin(0,true,false);assert(!fetched.cardNeeded());
        for(uint32_t now=0;now<Trial::keepMs;now+=1000)assert(fetched.step(now,true,false,true)==Trial::Do::Wait);
        assert(fetched.step(Trial::keepMs,true,false,true)==Trial::Do::Keep);
        Trial dark;dark.begin(0,true,false);                                               // The screen and the node link are asked of both.
        for(uint32_t now=0;now<Trial::mostMs;now+=1000)assert(dark.step(now,true,true,false)==Trial::Do::Wait);
        assert(dark.step(Trial::mostMs,true,true,false)==Trial::Do::GoBack);
        assert(said("OTA,CHECK,ONLINE",16)==Word::CheckOnline && said("OTA,CHECK",9)==Word::Check && said("OTA,CHECK,ONLIN",15)==Word::Nothing);
    }
    std::puts("manager ota fetch: all desk tests passed");
}
