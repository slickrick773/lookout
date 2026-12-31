#pragma once
// Updating the radio nodes over the air: what is on the card, and whose turn it is.
//
// The handheld holds a signed image for each kind of node board on its card, as
// tools/node_image.py writes them, and offers it to one node at a time over the node link
// (Skateboard's core/node_link.h, Update). The node fetches the image from the handheld's own
// access point, checks it, restarts into it, and keeps it once the handheld has answered it;
// docs/NODE_UPDATES.md has the whole of it. This is the part with no radio and no card in it:
// reading an image's description, and deciding at each word from a node what happens next.
#include "skateboard/core/node_link.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout::nodeupdate {
namespace link=skateboard::core::nodelink;

constexpr uint16_t firstBuild=11;                  // The first node build that takes an image over the air. Older ones are updated by USB.
// The numbers a node's firmware is built with (LOOKOUT_NODE_BOARD). 3 is the ESP32-S31-Zero, which is groundwork
// and not yet a node: its image is looked for and offered as the others are.
constexpr uint8_t boardXiao=1,boardDongle=2,boardS31=3;
constexpr uint16_t firstS31Build=3101;             // The ESP32-S31-Zero's builds are numbered from here; the C5 boards' stay below it.
constexpr std::size_t boardCount=3;
constexpr uint32_t largestImage=3264u*1024u;       // What a node's flash has room for (its two image places are this size each).
// The two files for a board, in the card's top folder.
inline void imagePath(char* out,std::size_t room,uint8_t board) {std::snprintf(out,room,"/lookout_node_%u.bin",static_cast<unsigned>(board));}
inline void descriptionPath(char* out,std::size_t room,uint8_t board) {std::snprintf(out,room,"/lookout_node_%u.upd",static_cast<unsigned>(board));}

// What a description says of its image.
struct Image {
    uint8_t board=0;
    uint16_t build=0;
    uint32_t size=0;
    uint8_t sha256[32]{};
    uint8_t signature[64]{};
    link::Offer offer(uint16_t port,const char* network,const char* passphrase) const {
        link::Offer o;
        o.board=board;o.build=build;o.size=size;std::memcpy(o.sha256,sha256,32);std::memcpy(o.signature,signature,64);o.port=port;
        std::snprintf(o.network,sizeof o.network,"%s",network);std::snprintf(o.passphrase,sizeof o.passphrase,"%s",passphrase);
        return o;
    }
};
namespace detail {
inline int hexDigit(char c) {return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:-1;}
inline bool hex(const char* text,std::size_t length,uint8_t* out,std::size_t bytes) {
    if(length!=2*bytes)return false;
    for(std::size_t i=0;i<bytes;++i) {
        const int high=hexDigit(text[2*i]),low=hexDigit(text[2*i+1]);
        if(high<0 || low<0)return false;
        out[i]=static_cast<uint8_t>(high<<4|low);
    }
    return true;
}
inline bool number(const char* text,std::size_t length,uint32_t most,uint32_t& out) {
    if(!length || length>10)return false;
    uint64_t value=0;
    for(std::size_t i=0;i<length;++i){if(text[i]<'0' || text[i]>'9')return false;value=value*10+static_cast<unsigned>(text[i]-'0');}
    if(!value || value>most)return false;
    out=static_cast<uint32_t>(value);
    return true;
}
}
// A description, as written: one `name=value` to a line. False unless it says it is one, and
// names the board, the build, the size, the SHA-256 and the signature, each once and well
// formed. A line it does not know is refused too: this file says what a node will run.
inline bool parseDescription(const char* text,std::size_t length,Image& out) {
    Image image;unsigned seen=0;
    for(std::size_t at=0;at<length;) {
        std::size_t end=at;while(end<length && text[end]!='\n')++end;
        std::size_t stop=end;if(stop>at && text[stop-1]=='\r')--stop;
        if(stop>at) {
            std::size_t equals=at;while(equals<stop && text[equals]!='=')++equals;
            if(equals==stop)return false;
            const std::size_t name=equals-at,value=stop-equals-1;const char* v=text+equals+1;
            auto is=[&](const char* word){return std::strlen(word)==name && !std::memcmp(text+at,word,name);};
            uint32_t n=0;unsigned bit=0;
            if(is("lookout_node_update")){bit=1;if(value!=1 || v[0]!='1')return false;}
            else if(is("board")){bit=2;if(!detail::number(v,value,255,n))return false;image.board=static_cast<uint8_t>(n);}
            else if(is("build")){bit=4;if(!detail::number(v,value,65535,n))return false;image.build=static_cast<uint16_t>(n);}
            else if(is("size")){bit=8;if(!detail::number(v,value,largestImage,n))return false;image.size=n;}
            else if(is("sha256")){bit=16;if(!detail::hex(v,value,image.sha256,32))return false;}
            else if(is("signature")){bit=32;if(!detail::hex(v,value,image.signature,64))return false;}
            else return false;
            if(seen&bit)return false;
            seen|=bit;
        }
        at=end+1;
    }
    if(seen!=63)return false;
    out=image;
    return true;
}

// One run: every node that says hello, and what has become of each. One node at a time is
// offered its image; the others wait their turn. Not safe from two tasks at once: the caller
// holds a lock around every call.
class Run {
public:
    static constexpr std::size_t most=32;          // As many as a board takes (lookout::mostNodes): one left out would stay on its old build under ALL DONE.
    enum class State : uint8_t {
        Empty,
        TooOld,          // A build from before nodes could do this: USB.
        Current,         // Already on the image's build, or a later one.
        NoImage,         // The card has no image for this node's board.
        Waiting,         // To be offered the image when its turn comes.
        Offered,         // Its turn: the offer goes with each answer to its hello until it says something.
        Fetching,        // It took the offer.
        Restarting,      // It has the image whole, and is restarting into it.
        Trial,           // It said hello on the new build, and has not yet said it kept it.
        Kept,            // It said so: the new image is the one that starts.
        Failed,
    };
    // Why a node failed, beyond the steps a node itself names (link::UpdateStep).
    enum : uint8_t {NoAnswer=200,NoWord=201};
    static constexpr uint8_t mostTries=3,mostOffers=10;
    static constexpr uint32_t fetchMs=180000,restartMs=90000,trialMs=90000,silentMs=30000;
    struct Node {
        uint8_t id[3]{};
        State state=State::Empty;
        uint8_t board=0;                           // 0 until the node has said.
        uint16_t build=0,offered=0;
        uint8_t why=0,tries=0,offers=0;
        uint32_t heardAt=0,since=0;
    };
    struct Counts {uint8_t heard=0,kept=0,current=0,tooOld=0,noImage=0,failed=0,toDo=0;};

    // The images found good on the card: any of them, or none.
    void images(const Image* xiao,const Image* dongle,const Image* s31=nullptr) {
        const Image* found[boardCount]={xiao,dongle,s31};
        for(std::size_t b=0;b<boardCount;++b){have_[b]=found[b]!=nullptr;if(found[b])image_[b]=*found[b];}
    }
    // A node said hello. The image to offer it now, or nullptr.
    const Image* hello(const uint8_t id[3],uint16_t build,uint32_t now) {
        Node* node=find(id);
        if(!node) {
            for(Node& n:nodes_)if(n.state==State::Empty){node=&n;break;}
            if(!node){++turnedAway_;return nullptr;}
            *node=Node{};std::memcpy(node->id,id,3);
        }
        node->build=build;node->heardAt=now;
        switch(node->state) {
        case State::Empty: case State::TooOld: case State::Current: case State::NoImage: case State::Waiting: sort(*node);break;
        case State::Fetching: case State::Restarting:
            if(build>=node->offered){node->state=State::Trial;node->since=now;}
            break;
        default: break;
        }
        if(target_<0 && node->state==State::Waiting)target_=static_cast<int>(node-nodes_);
        if(target_!=node-nodes_ || (node->state!=State::Waiting && node->state!=State::Offered))return nullptr;
        if(node->offers>=mostOffers){fail(*node,NoAnswer,false);return nullptr;}
        const Image* image=imageFor(*node);
        if(!image)return nullptr;
        if(node->state==State::Waiting){node->state=State::Offered;node->since=now;}
        ++node->offers;node->offered=image->build;
        return image;
    }
    // A node said what came of an offer.
    void updated(const uint8_t id[3],const link::UpdateState& said,uint32_t now) {
        Node* node=find(id);
        if(!node)return;
        node->board=said.board;node->heardAt=now;
        const bool mine=target_==node-nodes_;
        switch(said.step) {
        case link::Taken: if(node->state==State::Offered){node->state=State::Fetching;node->since=now;}break;
        case link::Fetched: if(node->state==State::Offered || node->state==State::Fetching){node->state=State::Restarting;node->since=now;}break;
        case link::Kept:
            if(node->state==State::Failed || node->state==State::Restarting || node->state==State::Trial || node->state==State::Fetching || node->state==State::Offered) {
                node->state=State::Kept;node->build=said.build;node->why=0;
                if(mine)target_=-1;
            }
            break;
        case link::WrongBoard:                     // It has said which board it is: the right image, if there is one.
            if(node->state==State::Offered){node->state=State::Waiting;node->offers=0;sort(*node);if(node->state!=State::Waiting && mine)target_=-1;}
            break;
        case link::NotNewer: if(node->state==State::Offered){node->state=State::Current;if(mine)target_=-1;}break;
        case link::BadSignature: case link::TooLarge: if(inHand(*node))fail(*node,said.step,false);break;
        case link::WentBack: case link::NotJoined: case link::NotFetched: case link::NotTheSame: case link::NotWritten:
            if(inHand(*node))fail(*node,said.step,true);
            break;
        default: break;
        }
    }
    // Time passing: a node whose turn it is and who has gone quiet gives its turn up.
    void tick(uint32_t now) {
        if(target_<0)return;
        Node& node=nodes_[target_];
        const uint32_t since=now-node.since;
        if(node.state==State::Fetching && since>=fetchMs)fail(node,NoWord,true);
        else if(node.state==State::Restarting && since>=restartMs)fail(node,NoWord,true);
        else if(node.state==State::Trial && since>=trialMs)fail(node,NoWord,true);
        else if((node.state==State::Waiting || node.state==State::Offered) && now-node.heardAt>=silentMs){node.state=State::Waiting;node.offers=0;target_=-1;}
    }
    Counts counts() const {
        Counts c;
        for(const Node& n:nodes_) {
            if(n.state==State::Empty)continue;
            ++c.heard;
            switch(n.state) {
            case State::Kept: ++c.kept;break;
            case State::Current: ++c.current;break;
            case State::TooOld: ++c.tooOld;break;
            case State::NoImage: ++c.noImage;break;
            case State::Failed: ++c.failed;break;
            default: ++c.toDo;break;
            }
        }
        return c;
    }
    // The node whose turn it is, or nullptr.
    const Node* target() const {return target_<0?nullptr:&nodes_[target_];}
    const Node& node(std::size_t index) const {return nodes_[index];}
    uint8_t lastFailure() const {return lastFailure_;}
    uint32_t turnedAway() const {return turnedAway_;}

private:
    Node* find(const uint8_t id[3]) {
        for(Node& n:nodes_)if(n.state!=State::Empty && !std::memcmp(n.id,id,3))return &n;
        return nullptr;
    }
    static bool inHand(const Node& n) {return n.state==State::Offered || n.state==State::Fetching || n.state==State::Restarting || n.state==State::Trial;}
    // The image for a node: its board's, or, until it has said which board it is, the one
    // with the latest build (a node of another board refuses it and says so).
    const Image* imageFor(const Node& n) const {
        if(n.board)return n.board<=boardCount && have_[n.board-1]?&image_[n.board-1]:nullptr;
        const Image* latest=nullptr;
        for(std::size_t b=0;b<boardCount;++b)if(have_[b] && (!latest || image_[b].build>latest->build))latest=&image_[b];
        return latest;
    }
    void sort(Node& n) const {
        const Image* image=imageFor(n);
        n.state=n.build<firstBuild?State::TooOld:!image?State::NoImage:n.build>=image->build?State::Current:State::Waiting;
    }
    void fail(Node& n,uint8_t why,bool again) {
        lastFailure_=why;
        if(target_==&n-nodes_)target_=-1;
        if(again && ++n.tries<mostTries){n.state=State::Waiting;n.offers=0;return;}
        n.state=State::Failed;n.why=why;
    }
    Node nodes_[most]{};
    Image image_[boardCount]{};bool have_[boardCount]{};
    int target_=-1;
    uint8_t lastFailure_=0;uint32_t turnedAway_=0;
};
}
