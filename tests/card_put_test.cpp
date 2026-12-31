// A file put on the card through the cable, at the desk: a made-up byte stream in, the
// answers and a card of memory out. Made-up contents only.
#include "card_put.h"
#include "node_update_plan.h"
#include "own_watch.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
using namespace lookout::cardput;
using Bytes=std::vector<uint8_t>;

// A card of memory. It can refuse, it can lie about what it wrote, and its power can be cut
// after so many changes: from then on nothing changes and everything is refused.
struct Card : Io {
    std::map<std::string,Bytes> files;
    std::string open;
    std::vector<Answer> said;
    int changesLeft=-1;                     // Not negative: the power goes after this many changes.
    bool refuseWrite=false,refuseCreate=false,refuseRename=false,flipOnWrite=false;
    unsigned writes=0;
    bool change() {if(changesLeft<0)return true;if(!changesLeft)return false;--changesLeft;return true;}
    bool create(const char* path) override {
        if(refuseCreate || !change())return false;
        files[path].clear();open=path;return true;
    }
    bool write(const uint8_t* bytes,std::size_t count) override {
        if(open.empty() || refuseWrite || !change())return false;
        Bytes& to=files[open];to.insert(to.end(),bytes,bytes+count);++writes;
        if(flipOnWrite)to.back()^=0x10;
        return true;
    }
    bool close() override {const bool was=!open.empty();open.clear();return was && changesLeft!=0;}
    int read(const char* path,uint32_t offset,uint8_t* out,std::size_t room) override {
        if(changesLeft==0)return -1;
        const auto found=files.find(path);
        if(found==files.end())return -1;
        const Bytes& from=found->second;
        if(offset>=from.size())return 0;
        const std::size_t count=std::min(room,from.size()-offset);
        std::memcpy(out,from.data()+offset,count);
        return static_cast<int>(count);
    }
    bool exists(const char* path) override {return files.count(path)!=0;}
    bool remove(const char* path) override {if(!files.count(path) || !change())return false;files.erase(path);return true;}
    bool rename(const char* from,const char* to) override {
        if(refuseRename || !files.count(from) || files.count(to) || !change())return false;
        files[to]=std::move(files[from]);files.erase(from);return true;
    }
    void say(const Answer& answer) override {said.push_back(answer);}
    Answer last() const {assert(!said.empty());return said.back();}
    // A serial line's speed, where the cable has one: what is offered, and what it was set to after which answer.
    std::vector<uint32_t> offered;uint32_t speedNow=115200;std::size_t saidAtSpeed=0;
    bool speedOffered(uint32_t baud) override {return std::find(offered.begin(),offered.end(),baud)!=offered.end();}
    void speed(uint32_t baud) override {speedNow=baud;saidAtSpeed=said.size();}
};

// The computer's side, written out again here so that the two tools are checked against
// this and not against themselves.
static std::string framed(const std::string& body) {
    char sum[16];
    std::snprintf(sum,sizeof sum," %08lx",static_cast<unsigned long>(lookout::zip::crc32(0,reinterpret_cast<const uint8_t*>(body.data()),body.size())));
    return "put "+body+sum;
}
static std::string base64(const uint8_t* bytes,std::size_t count) {
    static const char digits[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for(std::size_t i=0;i<count;i+=3) {
        const std::size_t have=std::min<std::size_t>(3,count-i);
        const uint32_t word=uint32_t(bytes[i])<<16|(have>1?uint32_t(bytes[i+1])<<8:0)|(have>2?bytes[i+2]:0);
        out+=digits[word>>18];out+=digits[word>>12&63];out+=have>1?digits[word>>6&63]:'=';out+=have>2?digits[word&63]:'=';
    }
    return out;
}
static std::string hex(const uint8_t* bytes,std::size_t count) {
    std::string out;char two[4];
    for(std::size_t i=0;i<count;++i){std::snprintf(two,sizeof two,"%02x",bytes[i]);out+=two;}
    return out;
}
static std::string shaOf(const Bytes& data) {
    Sha256 hash;hash.add(data.data(),data.size());uint8_t digest[32];hash.finish(digest);
    return hex(digest,32);
}
static std::string beginLine(const std::string& name,const Bytes& data) {return framed("b "+name+" "+std::to_string(data.size())+" "+shaOf(data));}
static std::string dataLine(const Bytes& data,std::size_t offset,std::size_t piece) {
    const std::size_t count=std::min(piece,data.size()-offset);
    return framed("d "+std::to_string(offset)+" "+base64(data.data()+offset,count));
}
// Contents no line reader would survive: line ends, returns, zeros and every other byte.
static Bytes madeUp(std::size_t count,uint32_t seed) {
    Bytes out(count);
    for(std::size_t i=0;i<count;++i) {
        seed=seed*1664525u+1013904223u;
        const uint8_t pick=static_cast<uint8_t>(seed>>24);
        out[i]=pick<40?'\n':pick<70?'\r':pick<90?0:static_cast<uint8_t>(seed>>16);
    }
    return out;
}

// A handheld at the desk: the working buffer, the line reader, and a clock the test moves.
struct Desk {
    std::vector<uint8_t> buffer=std::vector<uint8_t>(8192);
    char lineRoom[lineMost];
    Lines lines{lineRoom,sizeof lineRoom};
    Put put{buffer.data(),buffer.size()};
    Card card;
    Gate gate=Gate::Clear;
    uint32_t now=1000;
    unsigned notOurs=0;
    // Bytes as the port hands them over, however they are cut.
    void bytes(const std::string& stream) {
        for(const char c:stream) {
            const Lines::Got got=lines.byte(static_cast<uint8_t>(c));
            if(got==Lines::Got::Line){if(!put.line(lines.text(),lines.size(),now,gate,card))++notOurs;}
            else if(got==Lines::Got::TooLong)put.tooLong(lines.text(),lines.size(),card);
        }
    }
    Answer ask(const std::string& line) {const std::size_t before=card.said.size();bytes(line+"\n");assert(card.said.size()==before+1);return card.last();}
    Answer poll() {put.poll(now,gate,card);return card.said.empty()?Answer{}:card.last();}
    // Begin, every piece, end, and the reading back: the whole of a good transfer.
    Answer send(const std::string& name,const Bytes& data,std::size_t piece=pieceUsual) {
        Answer a=ask(beginLine(name,data));
        if(!a.ok)return a;
        for(std::size_t at=a.at;at<data.size();at=a.at){a=ask(dataLine(data,at,piece));if(!a.ok)return a;}
        a=ask(framed("e"));
        if(!a.ok)return a;
        for(int i=0;i<100000 && put.active();++i)poll();
        return card.last();
    }
};
static bool is(const Answer& a,bool ok,uint32_t at,Why why) {return a.ok==ok && a.at==at && a.why==why;}

int main() {
    // ---- The hash and the packing, against values known from elsewhere ----
    {
        const Bytes abc{'a','b','c'};
        assert(shaOf(abc)=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        assert(shaOf({})=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
        const std::string two="abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
        assert(shaOf(Bytes(two.begin(),two.end()))=="248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
        assert(shaOf(Bytes(1000000,'a'))=="cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
        uint8_t out[8];
        assert(detail::base64("TWFu",4,out,sizeof out)==3 && !std::memcmp(out,"Man",3));
        assert(detail::base64("TWE=",4,out,sizeof out)==2 && detail::base64("TQ==",4,out,sizeof out)==1);
        assert(detail::base64("TQ=a",4,out,sizeof out)<0 && detail::base64("TQ==TWFu",8,out,sizeof out)<0);
        assert(detail::base64("TWF",3,out,sizeof out)<0 && detail::base64("TW\nu",4,out,sizeof out)<0 && detail::base64("",0,out,sizeof out)<0);
        assert(detail::base64("TWFuTWFuTWFu",12,out,sizeof out)<0);       // More than there is room for.
        char line[48];
        assert(format(line,sizeof line,{true,150,Why::Go})==23 && std::string(line)=="PUT,ok=1,at=150,why=go\n");
        assert(format(line,sizeof line,{false,0,Why::NoCard})>0 && std::string(line)=="PUT,ok=0,at=0,why=nocard\n");
        // The checksum is the one zip and every computer's library has.
        assert(framed("?")=="put ? 6464c2b0");
        assert(lookout::zip::crc32(0,reinterpret_cast<const uint8_t*>("123456789"),9)==0xCBF43926u);
    }

    // ---- The names are the ones the node update reads, and nothing else ----
    {
        namespace plan=lookout::nodeupdate;
        assert(imageMost==plan::largestImage);
        for(uint8_t board=1;board<=plan::boardCount;++board) {
            char path[32];
            plan::imagePath(path,sizeof path,board);assert(find(path+1,std::strlen(path+1)));
            plan::descriptionPath(path,sizeof path,board);assert(find(path+1,std::strlen(path+1))->most==descriptionMost);
        }
        // The names file, two files a board, the holder's own watch names, and the card pack's list and notice.
        assert(sizeof allowed/sizeof allowed[0]==1+2*plan::boardCount+2*2+1+2);
        assert(watchMost==lookout::ownwatch::fileMost && find(lookout::ownwatch::fileName,std::strlen(lookout::ownwatch::fileName))->most==watchMost);
        assert(find("lookout_card.json",17)->most==textMost && find("vendors_notice.txt",18)->most==textMost);
        for(const Allowed& one:allowed)assert(std::strlen(one.name)<nameMost);
        const Bytes small=madeUp(10,1);
        for(const char* name:{"notes.txt","/vendors.bin","../vendors.bin","sub/vendors.bin","VENDORS.BIN","vendors.bin.old","vendors.bi",
                              "lookout_put.tmp","lookout_node_4.bin","lookout_node_0.upd","lookout_wardrive_001.csv","lookout_upload.txt",".","vendors.bin/"}) {
            Desk desk;
            assert(is(desk.ask(beginLine(name,small)),false,0,Why::Name));
            assert(desk.card.files.empty() && !desk.put.active());
        }
        // A name with a space in it is not a line that reads.
        {Desk desk;assert(is(desk.ask(beginLine("vendors.bin x",small)),false,0,Why::Form));}
        // No bytes, and more than each may have.
        Desk desk;
        assert(is(desk.ask(framed("b vendors.bin 0 "+shaOf({}))),false,0,Why::Size));
        assert(is(desk.ask(framed("b vendors.bin "+std::to_string(vendorsMost+1)+" "+shaOf({}))),false,0,Why::Size));
        assert(is(desk.ask(framed("b lookout_node_1.bin "+std::to_string(imageMost+1)+" "+shaOf({}))),false,0,Why::Size));
        assert(is(desk.ask(framed("b lookout_node_2.upd 1024 "+shaOf({}))),false,0,Why::Size));
        assert(is(desk.ask(framed("b lookout_node_2.upd 1023 "+shaOf({}))),true,0,Why::Go));
        assert(is(desk.ask(framed("b vendors.bin 12 abcd")),false,0,Why::Form));       // Not a SHA-256.
        assert(is(desk.ask(framed("b vendors.bin 1e3 "+shaOf({}))),false,0,Why::Form));
    }

    // ---- A whole file, through a port that carries other lines and cuts bytes anywhere ----
    {
        Desk desk;
        const Bytes before=madeUp(5000,7),data=madeUp(100003,3);
        desk.card.files["/vendors.bin"]=before;
        desk.card.files["/lookout_node_1.upd"]=madeUp(300,9);
        // Lines that are not ours pass untouched and unanswered, with either line end.
        desk.bytes("spec turn 40\r\n\n\rSTATUS\n");
        assert(desk.notOurs==3 && desk.card.said.empty());
        assert(is(desk.ask(beginLine("vendors.bin",data)+"\r"),true,0,Why::Go));
        assert(desk.card.files.at("/vendors.bin")==before);                // Not touched while the new one arrives.
        std::size_t at=0;unsigned pieces=0;
        while(at<data.size()) {
            desk.bytes("pace 15 4 1000\n");                                 // Another command between two pieces.
            const Answer a=desk.ask(dataLine(data,at,pieceUsual));
            assert(a.ok && a.why==Why::Go && a.at==std::min(at+pieceUsual,data.size()));
            at=a.at;++pieces;
        }
        assert(pieces==667 && dataLine(data,0,pieceUsual).size()+1==218);   // A line of the usual piece, its end included, early in a file.
        assert(dataLine(data,100000,3).size()<256 && framed("d 8388607 "+std::string(200,'A')).size()+1==224);   // And at the far end of the largest.
        assert(desk.card.files.at(tempPath).size()<data.size());           // The last pieces are still in the buffer.
        assert(is(desk.ask(framed("e")),true,100003,Why::Checking));
        assert(is(desk.ask(framed("?")),true,100003,Why::Checking));
        assert(is(desk.ask(framed("e")),true,100003,Why::Checking));        // Asked twice: the same answer, nothing done twice.
        const std::size_t saidBefore=desk.card.said.size();
        unsigned polls=0;
        while(desk.put.active()){desk.poll();++polls;}
        assert(polls==13 && desk.card.said.size()==saidBefore+1);           // 100,003 bytes read back 8,192 at a time; one line said.
        assert(is(desk.card.last(),true,100003,Why::Done));
        assert(desk.card.files.at("/vendors.bin")==data && !desk.card.exists(tempPath) && !desk.card.exists("/vendors.bin.old"));
        assert(desk.card.files.size()==2 && desk.card.files.at("/lookout_node_1.upd")==madeUp(300,9));
        assert(std::string(desk.put.finished())=="vendors.bin" && !desk.put.finished());
        // The answer to end lost: asked again, the same word.
        assert(is(desk.ask(framed("e")),true,100003,Why::Done) && is(desk.ask(framed("?")),true,100003,Why::Done));
        assert(desk.put.filesDone()==1 && desk.put.filesFailed()==0 && desk.put.linesRefused()==0);
        // Writes went to the card in buffers, not a piece at a time.
        assert(desk.card.writes<=14);
        // A file with nothing before it, in the largest pieces, and one of a single byte.
        assert(is(desk.send("lookout_node_2.bin",madeUp(70001,11),pieceMost),true,70001,Why::Done));
        assert(desk.card.files.at("/lookout_node_2.bin")==madeUp(70001,11));
        assert(is(desk.send("lookout_node_2.upd",{'x'}),true,1,Why::Done) && desk.card.files.at("/lookout_node_2.upd")==Bytes{'x'});
        assert(!desk.card.exists(tempPath));
    }

    // ---- A piece repeated, skipped, garbled, cut short, run into the next ----
    {
        Desk desk;
        const Bytes data=madeUp(2000,21);
        assert(desk.ask(beginLine("lookout_node_1.bin",data)).ok);
        const std::string first=dataLine(data,0,150),second=dataLine(data,150,150),third=dataLine(data,300,150);
        assert(is(desk.ask(first),true,150,Why::Go));
        // Its answer was lost and it comes again: told where the next one starts, written once.
        assert(is(desk.ask(first),false,150,Why::Order) && desk.put.piecesRepeated()==1);
        // One skipped.
        assert(is(desk.ask(third),false,150,Why::Order));
        // One character changed on the way, in the data and in the checksum.
        std::string garbled=second;garbled[20]=garbled[20]=='A'?'B':'A';
        assert(is(desk.ask(garbled),false,150,Why::Crc));
        garbled=second;garbled.back()=garbled.back()=='0'?'1':'0';
        assert(is(desk.ask(garbled),false,150,Why::Crc));
        // Cut short: the rest never came, and the next line ran into it.
        const std::size_t before=desk.card.said.size();
        desk.bytes(second.substr(0,90)+second+"\n");
        assert(desk.card.said.size()==before+1 && is(desk.card.last(),false,150,Why::Crc));
        // A line with no checksum at all, and one with a word too many.
        assert(is(desk.ask("put d 150 AAAA"),false,150,Why::Form));
        assert(is(desk.ask(framed("e now")),false,150,Why::Form) && is(desk.ask(framed("q")),false,150,Why::Form));
        assert(is(desk.ask(framed("d 150 AAA")),false,150,Why::Form) && is(desk.ask(framed("d 150")),false,150,Why::Form));
        // Longer than any line taken: said once, and the line after it is read as itself.
        desk.bytes("put d 150 "+std::string(700,'A')+"\n");
        assert(is(desk.card.last(),false,150,Why::Long));
        const std::size_t quiet=desk.card.said.size();
        desk.bytes(std::string(900,'z')+"\n");                                // Not ours: nothing said.
        assert(desk.card.said.size()==quiet);
        // More in a piece than a line may carry, and a piece that runs past the end.
        assert(is(desk.ask(framed("d 150 "+std::string(484,'A'))),false,150,Why::Form));
        // End asked for early: refused, and the transfer goes on.
        assert(is(desk.ask(framed("e")),false,150,Why::Short));
        assert(is(desk.ask(second),true,300,Why::Go) && is(desk.ask(third),true,450,Why::Go));
        std::size_t at=450;
        while(at<1950){const Answer a=desk.ask(dataLine(data,at,150));assert(a.ok);at=a.at;}
        const Bytes over=madeUp(60,5);
        assert(is(desk.ask(framed("d 1950 "+base64(over.data(),60))),false,1950,Why::Size));
        assert(is(desk.ask(dataLine(data,1950,150)),true,2000,Why::Go));
        assert(is(desk.ask(dataLine(data,1850,150)),false,2000,Why::Order));  // The last one again.
        assert(desk.ask(framed("e")).ok);
        while(desk.put.active())desk.poll();
        assert(is(desk.card.last(),true,2000,Why::Done) && desk.card.files.at("/lookout_node_1.bin")==data);
    }

    // ---- What the handheld is doing: refused at the start, dropped under way ----
    {
        const Bytes before=madeUp(900,2),data=madeUp(900,4);
        const struct {Gate gate;Why why;} each[]={{Gate::NoCard,Why::NoCard},{Gate::Recording,Why::Recording},{Gate::Update,Why::Update},{Gate::Busy,Why::Busy}};
        for(const auto& one:each) {
            Desk desk;desk.card.files["/vendors.bin"]=before;
            desk.gate=one.gate;
            assert(is(desk.ask(beginLine("vendors.bin",data)),false,0,one.why));
            desk.poll();
            assert(!desk.put.active() && desk.card.files.size()==1 && desk.card.files.at("/vendors.bin")==before);
            // Clear again: taken. Then the same thing starts in the middle of the file.
            desk.gate=Gate::Clear;
            assert(desk.ask(beginLine("vendors.bin",data)).ok && is(desk.ask(dataLine(data,0,150)),true,150,Why::Go));
            desk.gate=one.gate;
            assert(is(desk.poll(),false,150,one.why) && !desk.put.active());
            assert(desk.card.files.size()==1 && desk.card.files.at("/vendors.bin")==before);
            assert(is(desk.ask(dataLine(data,150,150)),false,0,Why::Idle));
            assert(is(desk.ask(framed("?")),false,150,one.why));               // What became of it is still told.
            // And in the middle of the reading back.
            desk.gate=Gate::Clear;
            Answer a=desk.ask(beginLine("vendors.bin",data));
            for(std::size_t at=0;at<data.size();at=a.at)a=desk.ask(dataLine(data,at,150));
            assert(is(desk.ask(framed("e")),true,900,Why::Checking));
            desk.gate=one.gate;
            assert(is(desk.poll(),false,900,one.why) && desk.card.files.size()==1 && desk.card.files.at("/vendors.bin")==before);
            assert(desk.put.filesFailed()==2 && desk.put.filesDone()==0);
        }
    }

    // ---- Stalled, stopped, started over ----
    {
        Desk desk;
        const Bytes before=madeUp(400,6),data=madeUp(1200,8),other=madeUp(700,10);
        desk.card.files["/vendors.bin"]=before;
        assert(desk.ask(beginLine("vendors.bin",data)).ok && desk.ask(dataLine(data,0,150)).ok);
        // Nothing for just under a minute: still waiting. A line that is not the next piece
        // still says the computer is there.
        desk.now+=quietMs-1;desk.poll();assert(desk.put.active());
        assert(is(desk.ask(dataLine(data,0,150)),false,150,Why::Order));
        desk.now+=quietMs-1;desk.poll();assert(desk.put.active());
        // A minute: dropped, the temporary file gone, the old file as it was.
        desk.now+=1;
        assert(is(desk.poll(),false,150,Why::Quiet) && !desk.put.active());
        assert(desk.card.files.size()==1 && desk.card.files.at("/vendors.bin")==before);
        assert(is(desk.ask(dataLine(data,150,150)),false,0,Why::Idle) && is(desk.ask(framed("e")),false,0,Why::Idle));
        // The clock going round changes nothing.
        desk.now=0xFFFFFF00u;
        assert(desk.ask(beginLine("vendors.bin",data)).ok && desk.ask(dataLine(data,0,150)).ok);
        desk.now+=0x200;desk.poll();assert(desk.put.active());
        // The same begin again: carried on from where it stands.
        assert(is(desk.ask(beginLine("vendors.bin",data)),true,150,Why::Go));
        assert(is(desk.ask(dataLine(data,150,150)),true,300,Why::Go));
        // Another file begun in the middle: the first is dropped and the new one starts clean.
        assert(is(desk.ask(beginLine("lookout_node_1.bin",other)),true,0,Why::Go));
        assert(desk.card.files.at(tempPath).empty());
        assert(is(desk.send("lookout_node_1.bin",other),true,700,Why::Done) && desk.card.files.at("/lookout_node_1.bin")==other);
        assert(desk.card.files.at("/vendors.bin")==before);
        // Abort: what was taken goes; with nothing under way it is still answered.
        assert(desk.ask(beginLine("vendors.bin",data)).ok && desk.ask(dataLine(data,0,150)).ok);
        assert(is(desk.ask(framed("x")),true,0,Why::Stopped) && !desk.put.active() && !desk.card.exists(tempPath));
        assert(is(desk.ask(framed("x")),true,0,Why::Stopped) && desk.card.files.at("/vendors.bin")==before);
        // A begin while a file is being read back waits its turn.
        Answer a=desk.ask(beginLine("vendors.bin",data));
        for(std::size_t at=0;at<data.size();at=a.at)a=desk.ask(dataLine(data,at,150));
        assert(desk.ask(framed("e")).ok);
        assert(is(desk.ask(beginLine("lookout_node_1.upd",other)),false,1200,Why::Busy));
        assert(is(desk.ask(dataLine(data,0,150)),false,1200,Why::Checking));
        while(desk.put.active())desk.poll();
        assert(desk.card.files.at("/vendors.bin")==data);
    }

    // ---- The card refuses, or does not hold what it was given ----
    {
        const Bytes before=madeUp(500,12),data=madeUp(20000,13);
        // The SHA-256 named is another file's.
        {
            Desk desk;desk.card.files["/vendors.bin"]=before;
            Answer a=desk.ask(framed("b vendors.bin 20000 "+shaOf(before)));
            for(std::size_t at=0;at<data.size();at=a.at)a=desk.ask(dataLine(data,at,150));
            assert(desk.ask(framed("e")).ok);
            while(desk.put.active())desk.poll();
            assert(is(desk.card.last(),false,20000,Why::Hash) && desk.card.files.size()==1 && desk.card.files.at("/vendors.bin")==before);
            assert(!desk.put.finished());
            assert(is(desk.ask(framed("e")),false,0,Why::Idle) && is(desk.ask(framed("?")),false,20000,Why::Hash));
        }
        // The card changed a byte on the way down: caught by the reading back.
        {
            Desk desk;desk.card.files["/vendors.bin"]=before;desk.card.flipOnWrite=true;
            assert(is(desk.send("vendors.bin",data),false,20000,Why::Hash));
            assert(desk.card.files.size()==1 && desk.card.files.at("/vendors.bin")==before);
        }
        // The temporary file cannot be made; a write is refused in the middle, and at the end.
        {
            Desk desk;desk.card.files["/vendors.bin"]=before;desk.card.refuseCreate=true;
            assert(is(desk.ask(beginLine("vendors.bin",data)),false,0,Why::Card) && !desk.put.active());
            desk.card.refuseCreate=false;desk.card.refuseWrite=true;
            Answer a=desk.ask(beginLine("vendors.bin",data));
            for(std::size_t at=0;a.ok && at<data.size();at=a.at)a=desk.ask(dataLine(data,at,150));
            assert(!a.ok && a.why==Why::Card && a.at>7000 && a.at<data.size() && !desk.put.active());
            assert(desk.card.files.size()==1 && desk.card.files.at("/vendors.bin")==before);
            const Bytes little=madeUp(300,14);
            assert(is(desk.send("vendors.bin",little),false,300,Why::Card) && desk.card.files.at("/vendors.bin")==before);
            desk.card.refuseWrite=false;
            assert(is(desk.send("vendors.bin",little),true,300,Why::Done) && desk.card.files.at("/vendors.bin")==little);
        }
        // The name cannot be given: the old file is back under it.
        {
            Desk desk;desk.card.files["/vendors.bin"]=before;desk.card.refuseRename=true;
            assert(is(desk.send("vendors.bin",data),false,20000,Why::Swap));
            assert(desk.card.files.size()==1 && desk.card.files.at("/vendors.bin")==before);
        }
        // No buffer to work in: nothing is taken.
        {
            Card card;Put none(nullptr,0);
            const std::string line=beginLine("vendors.bin",data);
            assert(none.line(line.data(),line.size(),0,Gate::Clear,card) && is(card.last(),false,0,Why::Busy));
        }
    }

    // ---- The power cut after every change the card can take ----
    {
        const Bytes before=madeUp(3000,15),data=madeUp(30000,16);
        unsigned wholeOld=0,wholeNew=0,aside=0;
        for(int cut=0;;++cut) {
            Desk desk;desk.card.files["/vendors.bin"]=before;desk.card.changesLeft=cut;
            const Answer end=desk.send("vendors.bin",data);
            const bool finished=desk.card.changesLeft>0;
            // What the card holds now, whatever was said.
            auto& files=desk.card.files;
            const bool named=files.count("/vendors.bin")!=0;
            if(named && files.at("/vendors.bin")==before)++wholeOld;
            else if(named && files.at("/vendors.bin")==data){++wholeNew;assert(!finished || is(end,true,30000,Why::Done));}
            else {assert(!named && files.at("/vendors.bin.old")==before && files.at(tempPath)==data);++aside;}
            // Never told done with anything but the new file under the name.
            if(end.ok && end.why==Why::Done)assert(named && files.at("/vendors.bin")==data);
            // The next start: a handheld with the power back, and the same file sent again.
            Desk next;next.card.files=files;
            assert(is(next.ask(beginLine("vendors.bin",data)),true,0,Why::Go));
            assert(next.card.files.count("/vendors.bin") && (next.card.files.at("/vendors.bin")==before || next.card.files.at("/vendors.bin")==data));
            assert(is(next.send("vendors.bin",data),true,30000,Why::Done));
            assert(next.card.files.size()==1 && next.card.files.at("/vendors.bin")==data);
            if(finished)break;
            assert(cut<64);
        }
        assert(wholeOld>=5 && aside==1 && wholeNew>=2);
    }
    // ---- Another speed for the line: only where one is offered, only between files, and after its answer ----
    {
        Desk handheld;                                      // A handheld's port has no speed: the line does not read.
        assert(is(handheld.ask(framed("s 230400")),false,0,Why::Form) && handheld.card.speedNow==115200);
        Desk board;board.card.offered={115200,230400};
        assert(is(board.ask(framed("s 460800")),false,0,Why::Form) && board.card.speedNow==115200);      // Not one it offers.
        assert(is(board.ask(framed("s")),false,0,Why::Form) && is(board.ask(framed("s fast")),false,0,Why::Form));
        assert(is(board.ask(framed("s 230400 9")),false,0,Why::Form) && board.card.speedNow==115200);
        const std::size_t before=board.card.said.size();
        assert(is(board.ask(framed("s 230400")),true,0,Why::Speed));
        assert(board.card.speedNow==230400 && board.card.saidAtSpeed==before+1);                              // The answer first, then the change.
        const Bytes data=madeUp(1000,7);
        assert(is(board.ask(beginLine("vendors.bin",data)),true,0,Why::Go));
        assert(is(board.ask(framed("s 115200")),false,0,Why::Busy) && board.card.speedNow==230400);       // Not with a file under way.
        assert(is(board.ask(dataLine(data,0,pieceUsual)),true,pieceUsual,Why::Go));                           // And the file is none the worse.
        assert(is(board.ask(framed("x")),true,0,Why::Stopped));
        assert(is(board.ask(framed("s 115200")),true,0,Why::Speed) && board.card.speedNow==115200);
        assert(is(board.send("vendors.bin",data),true,1000,Why::Done) && board.card.files.at("/vendors.bin")==data);
    }
    std::puts("card put: names and sizes; a whole file through other lines; pieces repeated, skipped, garbled and run together; "
              "refused and dropped for a recording, an update and no card; a minute's quiet; the old file whole through a power cut at every step; another speed only where offered, between files, after its answer");
}
