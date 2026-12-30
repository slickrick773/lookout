#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "zip_one.h"

// Sending recordings to the services: everything that can be decided off the board.
//
//   which files are due        a closed recording, for each service that has a key and no mark
//   the uploaded marks         a small file beside each recording, a line for each thing sent
//   what a request looks like  to each service's own published description (see below)
//   what an answer means       sent, refused for good, try again, or stop asking this service
//
// The board does the rest: joins a network, opens the connection, streams the bytes.
//
// Where each format comes from:
//   Wardrift  "Wardrift API Docs v3" (revision 3): POST /v1/ingest/signals,
//             the character key in X-API-Key, the file itself as the body (text/csv, no
//             multipart), answered at once with 200 and a receipt. A body is at most 10 MiB and
//             200,000 records; the same bytes sent again answer `duplicate: true`.
//   WiGLE     api.wigle.net/swagger.json: POST /api/v2/file/upload, multipart/form-data with a
//             `file` part (a filename and the payload), Basic authentication with the API name
//             and token, answered 200 with `success` and transaction ids. At most 180 MiB.
//             "One or more files may be enclosed within a zip": so a recording, or each piece of a
//             long one, goes as one.
//   WDG Wars  its public pages, wdgwars.pl/press and /changelog (the full
//             description is behind its login and was not read): POST /api/upload-csv, multipart
//             like WiGLE's, the key in X-API-Key, answered in the same connection. Those pages do
//             not say what the part is called (`file`, as the operator's own public client has it),
//             name two size limits (30 and 40 MB: the lower one here), and do not show a good
//             answer (judge(), below, takes only one that says so).
//
// A recording too long for one Wardrift body goes to every service in the same pieces (Cutter, below).
namespace lookout::upload {

enum class Service : uint8_t {Wigle=0,Wardrift=1,WdgWars=2};
inline constexpr std::size_t serviceCount=3;
inline constexpr const char* markNames[serviceCount]={"wigle","wardrift","wdgwars"};
// A service with no published description to build against is never sent to.
inline constexpr bool described[serviceCount]={true,true,true};
// Whether SEND ALL sends to this service; one left out takes part only when recordings are named.
// All three since 2026-12-16, by the owner's word: the first SEND ALL after that sends WDG Wars
// every recording on the card it has not had.
inline constexpr bool inSendAll[serviceCount]={true,true,true};
inline bool takesPart(Service s,bool oneRecording) {return oneRecording || inSendAll[static_cast<std::size_t>(s)];}

// ---- The keys file -------------------------------------------------------------------------
// `lookout_upload.cfg` on the card, written by the owner: `name=value` lines, `#` comments.
// Nothing here is ever printed; present() is all the serial port and the screen may say.
struct Keys {
    static constexpr std::size_t room=96;
    char wifiName[33]{},wifiPassword[65]{};
    char wardriftKey[room]{},wigleName[room]{},wigleToken[room]{},wdgwarsKey[room]{};
    bool network() const {return wifiName[0];}
    bool present(Service s) const {
        return s==Service::Wardrift?wardriftKey[0]:s==Service::Wigle?wigleName[0] && wigleToken[0]:wdgwarsKey[0];
    }
    // Whether anything is sent to this service: a key, and a description to send by.
    bool on(Service s) const {return described[static_cast<std::size_t>(s)] && present(s);}
    void wipe() {volatile char* p=reinterpret_cast<volatile char*>(this);for(std::size_t i=0;i<sizeof *this;++i)p[i]=0;}
};
// Reads the whole text of the keys file. Returns how many lines it could not use (an unknown
// name, no `=`, a value too long): a count only, never the line.
inline unsigned parseKeys(const char* text,std::size_t size,Keys& keys) {
    struct Field {const char* name;char* to;std::size_t room;};
    const Field fields[]={{"wifi_name",keys.wifiName,sizeof keys.wifiName},{"wifi_password",keys.wifiPassword,sizeof keys.wifiPassword},
        {"wardrift_key",keys.wardriftKey,Keys::room},{"wigle_name",keys.wigleName,Keys::room},
        {"wigle_token",keys.wigleToken,Keys::room},{"wdgwars_key",keys.wdgwarsKey,Keys::room}};
    unsigned unused=0;
    for(std::size_t at=0;at<size;) {
        std::size_t end=at;while(end<size && text[end]!='\n')++end;
        std::size_t from=at,to=end;at=end+1;
        while(from<to && (text[from]==' ' || text[from]=='\t'))++from;
        while(to>from && (text[to-1]=='\r' || text[to-1]==' ' || text[to-1]=='\t'))--to;
        if(from==to || text[from]=='#')continue;
        const char* eq=static_cast<const char*>(std::memchr(text+from,'=',to-from));
        if(!eq){++unused;continue;}
        std::size_t nameEnd=static_cast<std::size_t>(eq-text);
        while(nameEnd>from && (text[nameEnd-1]==' ' || text[nameEnd-1]=='\t'))--nameEnd;
        std::size_t value=static_cast<std::size_t>(eq-text)+1;
        // A Wi-Fi name or password may begin or end with a space; only the others are trimmed.
        bool used=false;
        for(const auto& f:fields) {
            if(std::strlen(f.name)!=nameEnd-from || std::memcmp(f.name,text+from,nameEnd-from))continue;
            std::size_t v=value;
            if(std::strncmp(f.name,"wifi_",5))while(v<to && (text[v]==' ' || text[v]=='\t'))++v;
            if(to-v>=f.room)break;
            std::memcpy(f.to,text+v,to-v);f.to[to-v]=0;used=true;break;
        }
        if(!used)++unused;
    }
    return unused;
}

// ---- Changing the keys file on the board ---------------------------------------------------
// SETTINGS > UPLOADS types new values for some of the fields; the card task puts them into the
// file it has. Every line it was not asked to change stays as it was, comments and names it
// does not know included; the first line of a changed field takes the new value, a later line
// of the same field goes (parseKeys keeps the last), and a field the file lacks is added at the end.
enum class KeyField : uint8_t {WifiName=0,WifiPassword,WardriftKey,WigleName,WigleToken,WdgwarsKey};
inline constexpr std::size_t keyFieldCount=6;
inline constexpr const char* keyFieldNames[keyFieldCount]={"wifi_name","wifi_password","wardrift_key","wigle_name","wigle_token","wdgwars_key"};
// The longest value each field takes, the null not counted.
inline constexpr std::size_t keyFieldLongest[keyFieldCount]={32,64,Keys::room-1,Keys::room-1,Keys::room-1,Keys::room-1};
// The longest keys file the board reads or writes.
inline constexpr std::size_t keysFileLongest=2048;
struct KeyEdits {
    bool changed[keyFieldCount]{};
    char value[keyFieldCount][Keys::room]{};
    bool any() const {for(bool c:changed)if(c)return true;return false;}
    void set(KeyField f,const char* text) {
        const auto i=static_cast<std::size_t>(f);
        std::snprintf(value[i],sizeof value[i],"%.*s",static_cast<int>(keyFieldLongest[i]),text?text:"");changed[i]=true;
    }
    void wipe() {volatile char* p=reinterpret_cast<volatile char*>(this);for(std::size_t i=0;i<sizeof *this;++i)p[i]=0;}
};
// What the page may show about the file: the network's name, and which fields hold something.
// Never a password, key or token.
struct KeyStatus {
    char wifiName[33]{};
    bool present[keyFieldCount]{};
    static KeyStatus of(const Keys& k) {
        KeyStatus s;std::snprintf(s.wifiName,sizeof s.wifiName,"%s",k.wifiName);
        const char* f[keyFieldCount]={k.wifiName,k.wifiPassword,k.wardriftKey,k.wigleName,k.wigleToken,k.wdgwarsKey};
        for(std::size_t i=0;i<keyFieldCount;++i)s.present[i]=f[i][0];
        return s;
    }
};
// The file's new text in `out`. Returns its length, or 0 when it would not fit or a value holds
// a line break (which would make a line of its own). `text` may be empty: a new file.
inline std::size_t rewriteKeys(const char* text,std::size_t size,const KeyEdits& edits,char* out,std::size_t room) {
    for(std::size_t i=0;i<keyFieldCount;++i)
        if(edits.changed[i] && (std::strchr(edits.value[i],'\n') || std::strchr(edits.value[i],'\r')))return 0;
    std::size_t n=0;bool written[keyFieldCount]{};
    auto put=[&](const char* from,std::size_t length) {
        if(n+length>=room)return false;
        std::memcpy(out+n,from,length);n+=length;out[n]=0;return true;
    };
    auto putField=[&](std::size_t i) {
        return put(keyFieldNames[i],std::strlen(keyFieldNames[i])) && put("=",1) &&
               put(edits.value[i],std::strlen(edits.value[i])) && put("\n",1);
    };
    if(!room)return 0;
    out[0]=0;
    for(std::size_t at=0;at<size;) {
        std::size_t end=at;while(end<size && text[end]!='\n')++end;
        const std::size_t lineEnd=end<size?end+1:end;
        std::size_t from=at,to=end;
        while(from<to && (text[from]==' ' || text[from]=='\t'))++from;
        const char* eq=from<to && text[from]!='#'?static_cast<const char*>(std::memchr(text+from,'=',to-from)):nullptr;
        int field=-1;
        if(eq) {
            std::size_t nameEnd=static_cast<std::size_t>(eq-text);
            while(nameEnd>from && (text[nameEnd-1]==' ' || text[nameEnd-1]=='\t'))--nameEnd;
            for(std::size_t i=0;i<keyFieldCount;++i)
                if(std::strlen(keyFieldNames[i])==nameEnd-from && !std::memcmp(keyFieldNames[i],text+from,nameEnd-from))field=static_cast<int>(i);
        }
        if(field>=0 && edits.changed[field]) {
            if(!written[field] && !putField(static_cast<std::size_t>(field)))return 0;
            written[field]=true;
        } else {
            if(!put(text+at,lineEnd-at))return 0;
            if(end==size && end>at && !put("\n",1))return 0;   // The last line had no line break: give it one.
        }
        at=lineEnd;
    }
    for(std::size_t i=0;i<keyFieldCount;++i)if(edits.changed[i] && !written[i] && !putField(i))return 0;
    return n;
}

// The keys file has three names on the card. A change is written whole under the temporary one and read
// back, byte for byte, before anything is moved; only then does the file step aside to the old name, the new
// one take its place and the old one go. Whenever power is cut, this says which name holds a whole file: the
// file itself; else a temporary one beside an old one (the file only steps aside once the temporary one has
// been read back, so the old name being there is the proof); else the old one.
//
// A temporary file with neither of the others is the very first save cut short, and nothing says it was ever
// read back: it may be half a file. It is not taken for the keys.
// The keys are then not saved, the page says NO FILE, and they are typed again. That also drops a first save
// whose power went between the reading back and the renaming, which no name on the card can tell apart.
enum class KeysFile : uint8_t {None,Main,Temp,Old,Error};
constexpr KeysFile keysSource(bool main,bool temp,bool old) {return main?KeysFile::Main:temp && old?KeysFile::Temp:old?KeysFile::Old:KeysFile::None;}

// Disk: exists(KeysFile), rename(from,to), remove(KeysFile), write(KeysFile,text,bytes), and read(KeysFile,out,room)
// giving the file's length only when all of it was read, else -1.
// A cut-short change is finished first: whichever name holds the keys gets the file's own.
template <class Disk> bool settleKeys(Disk& d) {
    if(d.exists(KeysFile::Main))return true;
    const KeysFile from=keysSource(false,d.exists(KeysFile::Temp),d.exists(KeysFile::Old));
    return from==KeysFile::None || d.rename(from,KeysFile::Main);
}
// Puts `text` in the file's place. False leaves the keys as they were, readable under one of the names.
template <class Disk> bool replaceKeys(Disk& d,const char* text,std::size_t bytes,char* scratch,std::size_t room) {
    if(!settleKeys(d))return false;
    const bool had=d.exists(KeysFile::Main);
    // The file has its own name now, so the other two hold nothing wanted.
    if(d.exists(KeysFile::Temp) && !d.remove(KeysFile::Temp))return false;
    if(d.exists(KeysFile::Old) && !d.remove(KeysFile::Old))return false;
    if(!d.write(KeysFile::Temp,text,bytes)){d.remove(KeysFile::Temp);return false;}
    if(d.read(KeysFile::Temp,scratch,room)!=static_cast<int>(bytes) || std::memcmp(scratch,text,bytes)){d.remove(KeysFile::Temp);return false;}
    if(had && !d.rename(KeysFile::Main,KeysFile::Old)){d.remove(KeysFile::Temp);return false;}
    if(!d.rename(KeysFile::Temp,KeysFile::Main)){if(had && d.rename(KeysFile::Old,KeysFile::Main))d.remove(KeysFile::Temp);return false;}
    if(had)d.remove(KeysFile::Old);                 // Left behind it is only an older copy, and the next change removes it.
    return true;
}

// ---- The uploaded marks --------------------------------------------------------------------
// `lookout_wardrive_007.csv` has `lookout_wardrive_007.upl` beside it. Lines are only ever
// added, one for each thing a service answered for good:
//
//     wardrift 1830412 1/2 sent
//     wardrift 1830412 2/2 sent
//     wigle 1830412 1/1 refused 500
//
// service, the recording's size in bytes when it was sent, which part of how many, and what
// came of it. The size ties the mark to the file: a later recording that takes the same number
// has another size and is due again. A line cut short by power-off does not parse and counts
// for nothing, so that part is sent again, and the next mark is put on a line of its own; Wardrift and WiGLE take the same bytes twice without
// counting them twice (Wardrift says so; WiGLE keeps a transaction for each). WDG Wars' public
// pages say only that networks it has had before count as seen again.
//
// A long recording marked `1/1 sent` is one sent whole, before every service got it in pieces: it is had, and
// is not sent again as pieces.
inline constexpr std::size_t maxParts=32;
// Room for the marks of the longest recording at every service, a line of under 40 bytes for each part. With
// less, the oldest would be passed over and those parts sent twice.
inline constexpr std::size_t marksRoom=serviceCount*maxParts*40;
enum class Outcome : uint8_t {None=0,Sent=1,Refused=2};
struct Marks {
    struct Of {
        uint32_t size=0;uint8_t parts=0;
        uint32_t sent=0,refused=0;      // A bit for each part, part 1 in bit 0.
    } of[serviceCount];
    // Every part of this many answered, none of them refused.
    bool sent(Service s,uint32_t size) const {
        const auto& m=of[static_cast<std::size_t>(s)];
        return m.size==size && m.parts && m.sent==(m.parts>=32?~0u:(1u<<m.parts)-1);
    }
    // The service said no to some part, for good: it is not sent again by itself.
    bool refused(Service s,uint32_t size) const {
        const auto& m=of[static_cast<std::size_t>(s)];
        return m.size==size && m.refused;
    }
    bool partSent(Service s,uint32_t size,unsigned part,unsigned parts) const {
        const auto& m=of[static_cast<std::size_t>(s)];
        return m.size==size && m.parts==parts && part && part<=maxParts && (m.sent>>(part-1)&1);
    }
};
// One line for the marks file. Returns its length, or 0 if it would not fit.
inline std::size_t markLine(char* out,std::size_t room,Service s,uint32_t size,unsigned part,unsigned parts,Outcome outcome,int status=0) {
    if(!part || part>parts || parts>maxParts || outcome==Outcome::None)return 0;
    const int n=outcome==Outcome::Sent
        ?std::snprintf(out,room,"%s %lu %u/%u sent\n",markNames[static_cast<std::size_t>(s)],static_cast<unsigned long>(size),part,parts)
        :std::snprintf(out,room,"%s %lu %u/%u refused %d\n",markNames[static_cast<std::size_t>(s)],static_cast<unsigned long>(size),part,parts,status);
    return n>0 && static_cast<std::size_t>(n)<room?static_cast<std::size_t>(n):0;
}
// Reads a whole marks file. Lines that do not parse are skipped. Marks for a size other than
// `size` (the recording as it is now) are left out. If the file was once cut into another
// number of parts, only the lines since the change count.
inline Marks parseMarks(const char* text,std::size_t length,uint32_t size) {
    Marks marks;
    for(std::size_t at=0;at<length;) {
        const char* newline=static_cast<const char*>(std::memchr(text+at,'\n',length-at));
        if(!newline)break;                                  // No line end: cut short, not a mark.
        char line[64];const std::size_t n=static_cast<std::size_t>(newline-(text+at));
        const std::size_t start=at;at+=n+1;
        if(n>=sizeof line)continue;
        std::memcpy(line,text+start,n);line[n]=0;
        char name[12],word[12];unsigned long bytes=0;unsigned part=0,parts=0;int consumed=0;
        if(std::sscanf(line,"%11s %lu %u/%u %11s%n",name,&bytes,&part,&parts,word,&consumed)!=5)continue;
        if(bytes!=size || !part || part>parts || parts>maxParts)continue;
        const bool sent=!std::strcmp(word,"sent");
        if(!sent && std::strcmp(word,"refused"))continue;
        if(sent && line[consumed])continue;
        for(std::size_t s=0;s<serviceCount;++s) {
            if(std::strcmp(name,markNames[s]))continue;
            auto& m=marks.of[s];
            if(m.parts!=parts)m.sent=m.refused=0;          // Cut another way since: the newer lines stand.
            m.size=static_cast<uint32_t>(bytes);m.parts=static_cast<uint8_t>(parts);
            (sent?m.sent:m.refused)|=1u<<(part-1);
        }
    }
    return marks;
}
// The marks file's name for a recording's name; false if it is not a recording or will not fit.
inline bool marksName(char* out,std::size_t room,const char* recording) {
    static constexpr char prefix[]="lookout_wardrive_";
    const std::size_t n=std::strlen(recording);
    if(n<sizeof prefix+4 || std::strncmp(recording,prefix,sizeof prefix-1) || std::strcmp(recording+n-4,".csv") || n+1>room)return false;
    for(std::size_t i=sizeof prefix-1;i<n-4;++i)if(recording[i]<'0' || recording[i]>'9')return false;
    std::memcpy(out,recording,n-4);std::memcpy(out+n-4,".upl",5);
    return true;
}

// ---- Which files are due -------------------------------------------------------------------
struct Recording {
    uint32_t size=0;
    bool open=false;            // Being written now.
    uint32_t headerBytes=0;     // The two opening lines; a file no longer than that has no rows.
};
enum class Due : uint8_t {Yes,Off,Open,Empty,Sent,Refused,TooLarge};
// What each service takes in one file, by its own word.
inline constexpr uint32_t wardriftMost=10u*1024*1024,wardriftMostRows=200000;
inline constexpr uint32_t wigleMost=180u*1024*1024;
inline constexpr uint32_t wdgwarsMost=30000000;      // 30 MB, read the smaller way.
inline constexpr uint32_t fileMost[serviceCount]={wigleMost,wardriftMost,wdgwarsMost};      // In Service's order.
// What one body holds here, whichever service it is for: the smallest of those. No row is shorter than
// `leastRowBytes` (an address, a time, thirteen commas and the shortest of everything else is over sixty), so
// a body within the bytes is within the rows. The opening lines, and any row, are within `edgeBytes`.
inline constexpr uint32_t bodyMostBytes=10u*1024*1024,bodyMostRows=199000,leastRowBytes=53,edgeBytes=512;
static_assert(bodyMostBytes<=wardriftMost && bodyMostRows<=wardriftMostRows && bodyMostBytes/leastRowBytes<=bodyMostRows);
static_assert(bodyMostBytes+2*edgeBytes<=wigleMost && bodyMostBytes+2*edgeBytes<=wdgwarsMost);      // With the form round it (248 bytes) and over.
// The longest recording that is sure to go in `maxParts` pieces: each but the last is full to within a row,
// and gives up the room of the opening lines. About 335 MB.
inline constexpr uint32_t recordingMost=maxParts*(bodyMostBytes-2*edgeBytes);
inline Due due(Service s,const Keys& keys,const Recording& file,const Marks& marks) {
    if(!keys.on(s))return Due::Off;
    if(file.open)return Due::Open;
    if(file.size<=file.headerBytes)return Due::Empty;
    if(marks.sent(s,file.size))return Due::Sent;
    if(marks.refused(s,file.size))return Due::Refused;
    if(file.size>recordingMost)return Due::TooLarge;     // More pieces than there are marks for, at any service.
    return Due::Yes;
}

// ---- Cutting a long recording into parts ---------------------------------------------------
// Wardrift takes at most 10 MiB and 200,000 records in one body. A longer recording goes as
// several bodies, each the two opening lines and then whole rows. The cut depends only on the
// file's bytes, so a part sent again is the same bytes and the service knows it.
// The others get the same parts, though they take longer files: a part should pack into the room the board has
// for WiGLE's zip (by the ratio measured on shorter recordings; no part has been packed on a board yet), is under
// WDG Wars' limit, and is all that is lost when a connection breaks.
//
// Feed the file from its first byte; each time feed() returns true a part has ended and
// part() says where. finish() gives the last one.
class Cutter {
public:
    struct Part {uint32_t begin=0,end=0;};      // Rows only: [begin,end) of the file, after the opening lines.
    Cutter(uint32_t mostBytes=bodyMostBytes,uint32_t mostRows=bodyMostRows):mostBytes_(mostBytes),mostRows_(mostRows) {}
    // The opening lines, which every part begins with: [0,headerBytes()).
    uint32_t headerBytes() const {return header_;}
    // One byte at a time is plenty at card speed; the caller loops over its buffer.
    bool feed(uint8_t byte) {
        ++offset_;
        if(byte!='\n')return false;
        if(lines_<2){if(++lines_==2){header_=offset_;part_.begin=lineStart_=offset_;}return false;}
        // A row has ended at offset_. Does the part still fit with it in?
        bool cut=false;
        if(header_+(offset_-part_.begin)>mostBytes_ || rows_+1>mostRows_) {
            if(lineStart_>part_.begin){done_={part_.begin,lineStart_};part_.begin=lineStart_;rows_=0;cut=true;}
            // A single row longer than a body fits no part.
            if(header_+(offset_-part_.begin)>mostBytes_)tooLong_=true;
        }
        ++rows_;lineStart_=offset_;
        return cut;
    }
    Part part() const {return done_;}
    // The rows left over once the file has ended; false if there are none. A last line with
    // no line end is a row cut short and is left out.
    bool finish() {
        if(lines_<2 || lineStart_<=part_.begin)return false;
        done_={part_.begin,lineStart_};part_.begin=lineStart_;
        return true;
    }
    bool tooLong() const {return tooLong_;}
    uint32_t rowsEnd() const {return lineStart_;}      // Where the last whole row so far ends.
private:
    uint32_t mostBytes_,mostRows_,offset_=0,header_=0,lineStart_=0,rows_=0;
    unsigned lines_=0;bool tooLong_=false;
    Part part_,done_;
};

// Most recordings fit one body, and for those nothing needs counting: a file within the byte limit
// cannot hold more rows than the row limit. Such a file is sent from the end of its opening lines to
// the end of its last whole row, both found in its first and last few hundred bytes: it is read off
// the card once, not twice.
inline bool onePart(uint32_t size,uint32_t mostBytes=bodyMostBytes,uint32_t mostRows=bodyMostRows) {
    return size<=mostBytes && size/leastRowBytes<=mostRows;
}
// Where the two opening lines end, from the file's first bytes; 0 if they do not end within them.
inline uint32_t headerEnd(const uint8_t* first,std::size_t n) {
    unsigned lines=0;
    for(std::size_t i=0;i<n;++i)if(first[i]=='\n' && ++lines==2)return static_cast<uint32_t>(i+1);
    return 0;
}
// Where the last whole row ends, from the file's last bytes, which begin at `from`; 0 if no
// line ends within them.
inline uint32_t lastRowEnd(const uint8_t* last,std::size_t n,uint32_t from) {
    for(std::size_t i=n;i>0;--i)if(last[i-1]=='\n')return from+static_cast<uint32_t>(i);
    return 0;
}

// Where one recording's bodies begin and end. Finding that reads a long recording through, so it is kept from
// one service to the next: for that recording, that size and that mount of the card, and no other. The board
// gives it its room (about 300 bytes), outside internal memory, and forgets it when a run begins.
struct Cuts {
    // Unread: the card would not be read, or the run is over. OnlyWhole: a stretch with no line end is longer than a
    // body, which only a damaged file has. No part holds it, so the one part here is all the rows, for a service that
    // takes a file that long, as each was sent before there were parts.
    enum State : uint8_t {None,Ready,Unread,NoRows,CannotCut,OnlyWhole};
    State state=None;uint8_t count=0;uint16_t number=0;uint32_t size=0,card=0,headerBytes=0;
    Cutter::Part part[maxParts]{};
    bool of(uint32_t n,uint32_t bytes,uint32_t mount) const {return state!=None && number==n && size==bytes && card==mount;}
    void forget() {state=None;}
    Cutter::Part rows() const {return {part[0].begin,part[count-1].end};}       // All of them, once Ready.
    // The bytes of a body: the opening lines and its rows.
    uint32_t bodyBytes(unsigned p) const {return headerBytes+(part[p-1].end-part[p-1].begin);}
    bool goesTo(Service s) const {return state==Ready || (state==OnlyWhole && bodyBytes(1)<=fileMost[static_cast<std::size_t>(s)]-2*edgeBytes);}
};
// File: read(at,out,room) gives the bytes read, nought or less for none, and none from a file that is not `cuts.size`
// long (another card's, under the same number); stopped(), that the run is over; card(),
// a number that changes with each mount; alive(), called at each tenth of a long read. `io` holds edgeBytes or more.
// A long recording that could not be read through is not tried again for the next service. The answer is
// also left in `cuts`, but for a run that is over.
template <class File> Cuts::State findCuts(Cuts& cuts,File& f,uint32_t number,uint32_t size,uint8_t* io,std::size_t room,
                                           uint32_t mostBytes=bodyMostBytes,uint32_t mostRows=bodyMostRows) {
    const uint32_t card=f.card();
    if(cuts.of(number,size,card))return cuts.state;
    cuts.state=Cuts::None;cuts.count=0;cuts.headerBytes=0;cuts.number=static_cast<uint16_t>(number);cuts.size=size;cuts.card=card;
    if(onePart(size,mostBytes,mostRows)) {
        const uint32_t edge=size<edgeBytes?size:edgeBytes;
        int n=f.read(0,io,edge);
        if(n<=0)return Cuts::Unread;
        cuts.headerBytes=headerEnd(io,static_cast<std::size_t>(n));
        n=f.read(size-edge,io,edge);
        if(n<=0)return Cuts::Unread;
        const uint32_t end=lastRowEnd(io,static_cast<std::size_t>(n),size-edge);
        if(!cuts.headerBytes || end<=cuts.headerBytes)return cuts.state=Cuts::NoRows;
        cuts.part[0]={cuts.headerBytes,end};cuts.count=1;
    } else {
        bool fits=true;Cutter cutter(mostBytes,mostRows);
        const auto keep=[&] {if(cuts.count<maxParts)cuts.part[cuts.count++]=cutter.part();else fits=false;};
        const uint32_t tenth=size/10+1;
        for(uint32_t at=0,next=tenth;at<size;) {
            const int n=f.read(at,io,room<size-at?room:size-at);
            if(f.stopped())return Cuts::Unread;
            if(n<=0)return cuts.state=Cuts::Unread;
            for(int i=0;i<n;++i)if(cutter.feed(io[i]))keep();
            at+=static_cast<uint32_t>(n);
            if(at>=next){next+=tenth;f.alive();}
        }
        if(f.card()!=card)return Cuts::Unread;             // Part of one card and part of another, perhaps.
        if(cutter.finish())keep();
        cuts.headerBytes=cutter.headerBytes();
        if(cutter.tooLong()){cuts.part[0]={cuts.headerBytes,cutter.rowsEnd()};cuts.count=1;return cuts.state=Cuts::OnlyWhole;}
        if(!cuts.count)return cuts.state=Cuts::NoRows;
        if(!fits)return cuts.state=Cuts::CannotCut;
    }
    return cuts.state=Cuts::Ready;
}
// The name a body goes under: the recording's, and which part it is when there are several.
inline bool bodyName(char* out,std::size_t room,unsigned shown,unsigned part,unsigned parts) {
    const int n=parts>1?std::snprintf(out,room,"lookout_wardrive_%03u_part%u.csv",shown,part):std::snprintf(out,room,"lookout_wardrive_%03u.csv",shown);
    return n>0 && static_cast<std::size_t>(n)<room;
}

// How far a service is with a recording: across all its rows, whichever part is in hand, and never backwards.
// Parts it had in an earlier run count as gone. A part that is packed first is half way once it is packed.
// The run's own patience goes by something smaller, a tenth of the step in hand, or a very long
// recording over a slow line would look like one that has stopped.
class Way {
public:
    enum Step : uint8_t {Packing,SendingPacked,Sending};
    explicit Way(Cutter::Part rows):rows_(rows) {}
    // `bytes`: how much there is to do in this step. The same step begun again (a second try) starts it over.
    void step(Cutter::Part part,Step what,uint32_t bytes) {part_=part;step_=what;bytes_=bytes?bytes:1;done_=0;tenth_=0;settle();}
    // So many bytes further. True when that made another tenth of the step.
    bool moved(uint32_t by) {
        done_=by<bytes_-done_?done_+by:bytes_;settle();
        const auto tenth=static_cast<uint8_t>(10ull*done_/bytes_);
        if(tenth==tenth_)return false;
        tenth_=tenth;return true;
    }
    // By tens: the page is drawn again for each change.
    uint8_t percent() const {return percent_;}
private:
    void settle() {
        const uint64_t part=part_.end-part_.begin,whole=rows_.end>rows_.begin?rows_.end-rows_.begin:1,gone=part*done_/bytes_;
        const uint64_t halves=2ull*(part_.begin-rows_.begin)+(step_==Packing?gone:step_==SendingPacked?part+gone:2*gone);
        const auto now=static_cast<uint8_t>(100*halves/(2*whole)/10*10);
        if(now>percent_)percent_=now;
    }
    Cutter::Part rows_,part_;uint32_t bytes_=1,done_=0;Step step_=Sending;uint8_t tenth_=0,percent_=0;
};

// ---- What a request looks like -------------------------------------------------------------
inline std::size_t base64(char* out,std::size_t room,const uint8_t* in,std::size_t n) {
    static constexpr char set[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const std::size_t need=(n+2)/3*4;
    if(need+1>room)return 0;
    std::size_t o=0;
    for(std::size_t i=0;i<n;i+=3) {
        const uint32_t v=in[i]<<16 | (i+1<n?in[i+1]:0)<<8 | (i+2<n?in[i+2]:0);
        out[o++]=set[v>>18];out[o++]=set[v>>12&63];
        out[o++]=i+1<n?set[v>>6&63]:'=';out[o++]=i+2<n?set[v&63]:'=';
    }
    out[o]=0;return o;
}
// The request as the board sends it: the head (request line and headers, ending in a blank
// line), then `before`, then the file's bytes, then `after`. The head carries the key, so it
// is wiped after sending and never printed.
struct Request {
    const char* host="";
    char head[640]{};
    char before[320]{},after[256]{};
    std::size_t headBytes=0,beforeBytes=0,afterBytes=0;
    bool ok() const {return headBytes;}
    void wipe() {volatile char* p=head;for(std::size_t i=0;i<sizeof head;++i)p[i]=0;headBytes=0;}
};
inline constexpr char wardriftHost[]="wardrift.net";
inline constexpr char wigleHost[]="api.wigle.net";
inline constexpr char wdgwarsHost[]="wdgwars.pl";
// Longer than any name a row can hold, and with no comma, so no row can contain it.
inline constexpr char boundary[]="lookout-upload-boundary-4f1c9a7e2b6d4c0e9a3f5b8d7e6c1a2b3c4d5e6f";

// Wardrift: `fileBytes` is the whole body, the opening lines and this part's rows.
inline Request wardriftRequest(const Keys& keys,const char* fileName,uint32_t fileBytes) {
    Request r;r.host=wardriftHost;
    const int n=std::snprintf(r.head,sizeof r.head,
        "POST /v1/ingest/signals HTTP/1.1\r\nHost: %s\r\nX-API-Key: %s\r\nContent-Type: text/csv\r\n"
        "X-File-Name: %s\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n",
        wardriftHost,keys.wardriftKey,fileName,static_cast<unsigned long>(fileBytes));
    r.headBytes=n>0 && static_cast<std::size_t>(n)<sizeof r.head?static_cast<std::size_t>(n):0;
    return r;
}
// What goes round the recording when it is the one `file` part of a form. False if it does not fit.
inline bool formAround(Request& r,const char* fileName,const char* kind="text/csv") {
    const int b=std::snprintf(r.before,sizeof r.before,
        "--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"%s\"\r\nContent-Type: %s\r\n\r\n",boundary,fileName,kind);
    const int a=std::snprintf(r.after,sizeof r.after,"\r\n--%s--\r\n",boundary);
    if(b<=0 || static_cast<std::size_t>(b)>=sizeof r.before || a<=0 || static_cast<std::size_t>(a)>=sizeof r.after)return false;
    r.beforeBytes=static_cast<std::size_t>(b);r.afterBytes=static_cast<std::size_t>(a);
    return true;
}
// WiGLE: one `file` part holding the recording. `donate` is left out, which leaves commercial
// use of the data not allowed. With `packed` the part is a zip of it: `fileBytes` are then the packed
// bytes, and the zip's own opening and closing go in `before` and `after`.
inline Request wigleRequest(const Keys& keys,const char* fileName,uint32_t fileBytes,const zip::Contents* packed=nullptr) {
    Request r;r.host=wigleHost;
    char pair[2*Keys::room+2],basic[4*(sizeof pair+2)/3+1];
    const int p=std::snprintf(pair,sizeof pair,"%s:%s",keys.wigleName,keys.wigleToken);
    const bool coded=p>0 && base64(basic,sizeof basic,reinterpret_cast<const uint8_t*>(pair),static_cast<std::size_t>(p));
    char zipName[48];bool formed=false;
    if(!packed)formed=formAround(r,fileName);
    else if(const std::size_t stem=std::strlen(fileName);stem>4 && stem<sizeof zipName) {
        std::snprintf(zipName,sizeof zipName,"%.*s.zip",static_cast<int>(stem-4),fileName);
        formed=packed->packedBytes==fileBytes && formAround(r,zipName,"application/zip");
        const std::size_t opening=formed?zip::open(r.before+r.beforeBytes,sizeof r.before-r.beforeBytes,fileName,*packed):0;
        char ending[sizeof r.after];std::memcpy(ending,r.after,r.afterBytes);
        const std::size_t closing=opening?zip::close(r.after,sizeof r.after-r.afterBytes,fileName,*packed):0;
        formed=closing;if(formed){std::memcpy(r.after+closing,ending,r.afterBytes);r.beforeBytes+=opening;r.afterBytes+=closing;}
    }
    if(coded && formed) {
        const int n=std::snprintf(r.head,sizeof r.head,
            "POST /api/v2/file/upload HTTP/1.1\r\nHost: %s\r\nAuthorization: Basic %s\r\nAccept: application/json\r\n"
            "Content-Type: multipart/form-data; boundary=%s\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n",
            wigleHost,basic,boundary,static_cast<unsigned long>(r.beforeBytes+fileBytes+r.afterBytes));
        r.headBytes=n>0 && static_cast<std::size_t>(n)<sizeof r.head?static_cast<std::size_t>(n):0;
    }
    volatile char* w=pair;for(std::size_t i=0;i<sizeof pair;++i)w[i]=0;
    w=basic;for(std::size_t i=0;i<sizeof basic;++i)w[i]=0;
    return r;
}
// WDG Wars: the same form, with the key in a header. Plain text: whether the address takes gzip is
// not on its public pages. `?async=1` is left out; the service may still answer that the file waits its turn (202).
inline Request wdgwarsRequest(const Keys& keys,const char* fileName,uint32_t fileBytes) {
    Request r;r.host=wdgwarsHost;
    if(!formAround(r,fileName))return r;
    const int n=std::snprintf(r.head,sizeof r.head,
        "POST /api/upload-csv HTTP/1.1\r\nHost: %s\r\nX-API-Key: %s\r\nAccept: application/json\r\n"
        "Content-Type: multipart/form-data; boundary=%s\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n",
        wdgwarsHost,keys.wdgwarsKey,boundary,static_cast<unsigned long>(r.beforeBytes+fileBytes+r.afterBytes));
    r.headBytes=n>0 && static_cast<std::size_t>(n)<sizeof r.head?static_cast<std::size_t>(n):0;
    return r;
}

// ---- What an answer means ------------------------------------------------------------------
// The value of a true/false member of a JSON answer: 1, 0, or -1 if it is not there.
inline int jsonFlag(const char* body,const char* name) {
    char key[40];std::snprintf(key,sizeof key,"\"%s\"",name);
    const char* at=std::strstr(body,key);
    if(!at)return -1;
    at+=std::strlen(key);
    while(*at==' ' || *at=='\t' || *at=='\r' || *at=='\n')++at;
    if(*at++!=':')return -1;
    while(*at==' ' || *at=='\t' || *at=='\r' || *at=='\n')++at;
    return !std::strncmp(at,"true",4)?1:!std::strncmp(at,"false",5)?0:-1;
}
// Whether an error answer carries this code: {"error":"sequence_conflict",...}.
inline bool jsonError(const char* body,const char* code) {
    const char* at=std::strstr(body,"\"error\"");
    if(!at)return false;
    at=std::strchr(at+7,'"');
    return at && !std::strncmp(at+1,code,std::strlen(code)) && at[1+std::strlen(code)]=='"';
}
enum class Verdict : uint8_t {
    Sent,           // The service has it. Mark it.
    Refused,        // The service will never take these bytes. Mark it; do not send it again.
    Again,          // Send the same bytes again in this run, after a wait.
    Later,          // Leave it unmarked for another run; go on to the next file.
    StopService,    // The key is wrong or the day's allowance is used: no more to this service this run.
};
// `status` is the HTTP status, or 0 if the connection failed before one came.
inline Verdict judge(Service s,int status,const char* body) {
    if(status==0 || status==408 || (status>=502 && status<=504))return Verdict::Again;
    if(status==401 || status==403 || status==429)return Verdict::StopService;
    if(s==Service::Wardrift) {
        if(status==200)return Verdict::Sent;                // The receipt; `duplicate: true` is the same thing.
        if(status==409)return jsonError(body,"sequence_conflict")?Verdict::Again:Verdict::Refused;
        if(status==400 || status==413 || status==415)return Verdict::Refused;
        return Verdict::Later;
    }
    if(s==Service::Wigle) {
        // WiGLE's description gives 200 with `success`, and 500 for a file it cannot process.
        // A 500 can also be a passing fault, so it is not marked: the file stays due.
        if(status==200)return jsonFlag(body,"success")==1?Verdict::Sent:Verdict::Later;
        return Verdict::Later;
    }
    if(s==Service::WdgWars) {
        // Its public pages promise the upload's figures in a good answer and name no member that
        // says it went well. So a 200 is believed only if `ok` or `success` is true and neither is
        // false; any other 200 leaves the file unmarked. 202 is its word for a file taken in and
        // waiting its turn: the first real one (2026-12-16, 0.9 MB) was answered so without being
        // asked to, and it went up. It has the file, so it is marked; what comes of
        // it in the queue is not asked for.
        const int ok=jsonFlag(body,"ok"),success=jsonFlag(body,"success");
        if(status==200)return (ok==1 || success==1) && ok!=0 && success!=0?Verdict::Sent:Verdict::Later;
        if(status==202)return ok!=0 && success!=0?Verdict::Sent:Verdict::Later;
        if(status==400 || status==413 || status==415)return Verdict::Refused;
        return Verdict::Later;
    }
    return Verdict::StopService;
}
// The wait before sending the same bytes again, and when to give up for this run.
inline constexpr unsigned mostTries=3;
inline uint32_t waitMs(unsigned triesSoFar) {return !triesSoFar || triesSoFar>=mostTries?0:2000u<<(triesSoFar-1);}

} // namespace lookout::upload
