#pragma once
// The 4.3" board's own image fetched from the project's release page: the part with no network in it.
//
// Two files are asked for over a checked connection (HTTPS, port 443, the certificate checked against the
// build's bundle): the description first, which is small and signed, and only when UPDATE is tapped the image
// it describes. What is decided here: where the two files are, what is asked of a server, what its answer's
// first lines say, whether an answer that sends the board elsewhere is followed, and how much is taken.
// The firmware's half is firmware/s31_43c_manager/main/manager_ota_run.h. Desk-built: on no board.
//
// Nothing fetched is trusted for being fetched. The description is taken only if it is signed by the key this
// build carries (manager_ota.h), and the image only if it is the size and the SHA-256 that description says.
// The connection being checked keeps a stranger from wasting the board's time; it is not what the update
// rests on.
#include "manager_ota.h"
namespace lookout::manager::ota::fetch {

// WHERE THE RELEASES ARE. The folder the two files are fetched from, ending in a stroke: the description is
// this and lookout_board_1.upd, the image this and lookout_board_1.bin. It is the public project's newest
// release, so both files go into every release: with one that has neither, the board says NOT FETCHED.
inline constexpr char releaseAddress[]="https://github.com/slickrick773/lookout/releases/latest/download/";

constexpr std::size_t hostRoom=128,pathRoom=1792,headMost=16384,requestRoom=hostRoom+pathRoom+128;
// headMost: GitHub's first lines were 5,583 and 5,725 bytes when read (2026-12-27), one line of 4,203 in each; 4,096 refused them.
constexpr unsigned turnsMost=3;                  // Answers that send the board elsewhere, followed for one file.
constexpr unsigned hostsMost=1;                  // Of those, how many may name another host: the one that holds the files.
constexpr uint32_t joinMostMs=30000,openMostMs=20000,quietMostMs=20000;   // Joining; a connection made; no byte.
constexpr uint32_t descriptionMostMs=30000,imageMostMs=600000;           // One file, from its first asking.
constexpr unsigned connectTries=2;               // A connection not made is tried once more. What stops part way is not taken up again.

struct Address {char host[hostRoom]{};char path[pathRoom]{};};
namespace detail {
inline char lower(char c) {return c>='A' && c<='Z'?static_cast<char>(c+32):c;}
inline bool hostChar(char c) {return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='-' || c=='.';}
// Printable, and nothing that would begin another line of the request.
inline bool pathChar(char c) {return c>0x20 && c<0x7F;}
inline bool begins(const char* text,std::size_t length,const char* word) {
    const std::size_t n=std::strlen(word);
    if(length<n)return false;
    for(std::size_t i=0;i<n;++i)if(lower(text[i])!=word[i])return false;
    return true;
}
}
// https://host/path, and nothing else: no other scheme, no port, no name and password, no host that is a
// number or has no stop in it. A fragment is dropped.
inline bool parseAddress(const char* text,std::size_t length,Address& out) {
    static constexpr char scheme[]="https://";
    if(!detail::begins(text,length,scheme))return false;
    std::size_t at=sizeof scheme-1,end=at;
    while(end<length && text[end]!='/' && text[end]!='?' && text[end]!='#')++end;
    const std::size_t host=end-at;
    if(!host || host>=hostRoom)return false;
    Address a;bool stop=false,letter=false;
    for(std::size_t i=0;i<host;++i) {
        const char c=detail::lower(text[at+i]);
        if(!detail::hostChar(c))return false;                  // A colon or an at sign among them.
        stop=stop || c=='.';letter=letter || (c>='a' && c<='z');
        a.host[i]=c;
    }
    if(!stop || !letter || a.host[0]=='.' || a.host[0]=='-' || a.host[host-1]=='.' || a.host[host-1]=='-')return false;
    std::size_t n=0;
    if(end>=length || text[end]!='/')a.path[n++]='/';
    for(std::size_t i=end;i<length && text[i]!='#';++i) {
        if(!detail::pathChar(text[i]) || n+1>=pathRoom)return false;
        a.path[n++]=text[i];
    }
    a.path[n]=0;
    out=a;
    return true;
}
inline bool parseAddress(const char* text,Address& out) {return parseAddress(text,std::strlen(text),out);}
// One of the two files, in the folder `base` names.
inline bool fileAddress(const char* base,uint8_t board,bool description,Address& out) {
    char name[32],whole[hostRoom+pathRoom];
    if(description)descriptionPath(name,sizeof name,board);else imagePath(name,sizeof name,board);
    const std::size_t length=std::strlen(base);
    if(!length || base[length-1]!='/')return false;
    const int n=std::snprintf(whole,sizeof whole,"%s%s",base,name+1);      // The card's names begin with a stroke.
    return n>0 && static_cast<std::size_t>(n)<sizeof whole && parseAddress(whole,static_cast<std::size_t>(n),out);
}
// What is asked. Nothing of the board is said: no address, no build, no name but the product's.
inline std::size_t request(const Address& at,char* out,std::size_t room) {
    const int n=std::snprintf(out,room,"GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: lookout\r\nAccept: */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",at.path,at.host);
    return n>0 && static_cast<std::size_t>(n)<room?static_cast<std::size_t>(n):0;
}

// ---- An answer's first lines.
struct Head {
    int status=0;
    bool lengthSaid=false,inPieces=false,packed=false;   // Content-Length; Transfer-Encoding; Content-Encoding other than identity.
    uint32_t length=0;
    std::size_t bodyAt=0;                                // Where what follows the first lines begins, in the bytes given.
    char location[hostRoom+pathRoom]{};
};
enum class HeadRead : uint8_t {More,Good,Bad};
// `bytes`: all that has come so far. More until the blank line is there; Bad for anything that is not an
// HTTP/1.x answer, or that has not come whole in headMost.
inline HeadRead parseHead(const char* bytes,std::size_t have,Head& out) {
    std::size_t end=0;bool whole=false;
    for(;end+3<have;++end)if(bytes[end]=='\r' && bytes[end+1]=='\n' && bytes[end+2]=='\r' && bytes[end+3]=='\n'){whole=true;break;}
    if(!whole)return have>=headMost?HeadRead::Bad:HeadRead::More;
    Head h;h.bodyAt=end+4;
    // HTTP/1.1 200 ...
    if(end<12 || std::memcmp(bytes,"HTTP/1.",7) || (bytes[7]!='0' && bytes[7]!='1') || bytes[8]!=' ')return HeadRead::Bad;
    for(int i=9;i<12;++i){if(bytes[i]<'0' || bytes[i]>'9')return HeadRead::Bad;h.status=h.status*10+(bytes[i]-'0');}
    std::size_t at=0;while(at<end && bytes[at]!='\n')++at;
    for(++at;at<end;) {
        std::size_t stop=at;while(stop<end && bytes[stop]!='\r')++stop;
        std::size_t colon=at;while(colon<stop && bytes[colon]!=':')++colon;
        if(colon==stop)return HeadRead::Bad;
        std::size_t from=colon+1,to=stop;
        while(from<to && (bytes[from]==' ' || bytes[from]=='\t'))++from;
        while(to>from && (bytes[to-1]==' ' || bytes[to-1]=='\t'))--to;
        const std::size_t name=colon-at,value=to-from;
        const auto is=[&](const char* word){return std::strlen(word)==name && detail::begins(bytes+at,name,word);};
        if(is("content-length")) {
            uint32_t n=0;
            if(h.lengthSaid || !ota::detail::number(bytes+from,value,10,0xFFFFFFFFu,n))return HeadRead::Bad;   // Said twice is said wrongly.
            h.lengthSaid=true;h.length=n;
        } else if(is("transfer-encoding"))h.inPieces=true;
        else if(is("content-encoding"))h.packed=!(value==8 && detail::begins(bytes+from,value,"identity"));
        else if(is("location")) {
            if(value>=sizeof h.location)return HeadRead::Bad;
            std::memcpy(h.location,bytes+from,value);h.location[value]=0;
        }
        at=stop+2;
    }
    out=h;
    return HeadRead::Good;
}

// ---- One file, across the answers that send the board elsewhere.
enum class Next : uint8_t {
    Body,        // This answer carries the file: take `length` bytes.
    Turn,        // Ask again at `at`, which has been changed.
    Fail,        // Not the file, and nowhere to go.
};
struct Turns {unsigned turns=0,hosts=0;};
// `least` to `most`: how long the file may be. An answer must say its length, in so many bytes, not packed
// and not in pieces: nothing is taken whose end is not known before its first byte.
inline Next after(const Head& head,Address& at,Turns& turns,uint32_t least,uint32_t most) {
    if(head.status==200)return head.lengthSaid && !head.inPieces && !head.packed && head.length>=least && head.length<=most?Next::Body:Next::Fail;
    if(head.status!=301 && head.status!=302 && head.status!=303 && head.status!=307 && head.status!=308)return Next::Fail;
    if(!head.location[0] || turns.turns>=turnsMost)return Next::Fail;
    Address to;
    if(head.location[0]=='/' && head.location[1]!='/') {         // The same host, another path.
        to=at;const std::size_t n=std::strlen(head.location);
        if(n>=pathRoom)return Next::Fail;
        for(std::size_t i=0;i<n;++i)if(!detail::pathChar(head.location[i]))return Next::Fail;
        std::size_t keep=n;for(std::size_t i=0;i<n;++i)if(head.location[i]=='#'){keep=i;break;}
        std::memcpy(to.path,head.location,keep);to.path[keep]=0;
    } else if(!parseAddress(head.location,to))return Next::Fail; // Never to anything that is not https.
    if(std::strcmp(to.host,at.host)) {
        if(turns.hosts>=hostsMost)return Next::Fail;
        ++turns.hosts;
    }
    ++turns.turns;at=to;
    return Next::Turn;
}

// ---- What one fetch cost, for the cable: numbers only.
struct Tally {
    uint32_t bytes=0,joinMs=0,bodyMs=0,tookMs=0;     // Of the file; joining; from its first byte to its last; all of it.
    uint32_t retries=0,joinTries=0,turns=0;          // Connections made again; joinings tried; answers followed elsewhere.
    int status=0;                                    // The last answer's.
};
}
