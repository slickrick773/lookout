// Which board a node works for, and when a board says its standing: each alone, then one node between two
// boards with every word passed as the frame it would be on the air.
#include "board_standing.h"
#include "node_board_choice.h"
#include <cassert>
#include <cstdio>

using namespace lookout;
namespace link=skateboard::core::nodelink;
using Did=nodeboard::Choice::Did;

namespace {
const uint8_t handheld[6]{0x02,0xA0,0x11,0x22,0x33,0x44},board[6]{0x02,0xA0,0x55,0x66,0x77,0x88},third[6]{0x02,0xA0,0x99,0xAA,0xBB,0xCC};
const uint8_t nodeId[3]{0x0A,0x0B,0x0C},otherNode[3]{0x0A,0x0B,0x0D};

// A board that manages, as far as this goes: its standing, what it says, and which nodes it holds.
struct Board {
    explicit Board(const uint8_t* at):address(at) {}
    const uint8_t* address;standing::Says says;bool holds=false;uint32_t standings=0,assigns=0;
};
// One visit of the node to the meeting channel, with both boards listening. Returns what the node did.
struct Air {
    nodeboard::Choice node;uint32_t up=10,looks=0;
    // What a board does with a Hello it hears, and the node with the answer.
    void answer(Board& b,bool toIt,bool byAddress=true) {
        if(!toIt)return;
        uint8_t frame[link::maxFrame];
        if(b.says.hello(nodeId,up,byAddress)) {
            link::StandingNow s;s.standing=b.says.now();
            const std::size_t n=link::writeStanding(frame,sizeof frame,0,nodeId,s);assert(n);
            link::Header h;link::StandingNow back;assert(link::read(frame,n,0,h) && !std::memcmp(h.node,nodeId,3) && link::readStanding(frame,n,back));
            ++b.standings;node.said(b.address,back.standing);
        }
        if(!b.says.manages())return;                               // Off: its standing alone, and no Assign.
        ++b.assigns;
        node.assigned(b.address);
    }
    void visit(Board& one,Board& two) {
        up+=5;
        if(node.has()){answer(one,!std::memcmp(node.board(),one.address,6));answer(two,!std::memcmp(node.board(),two.address,6));}
        else {answer(one,true,false);answer(two,true,false);}      // With no board the Hello goes to everyone.
        one.holds=node.has() && !std::memcmp(node.board(),one.address,6);two.holds=node.has() && !std::memcmp(node.board(),two.address,6);
        if(!node.looks())return;
        ++looks;
        uint8_t frame[link::maxFrame];
        link::LookingNow l;l.standing=node.standing();
        const std::size_t n=link::writeLooking(frame,sizeof frame,0,nodeId,l);assert(n);
        for(Board* b:{&one,&two}) {
            link::LookingNow heard;assert(link::readLooking(frame,n,heard));
            if(!b->says.looking(nodeId,heard.standing,b->holds))continue;
            link::StandingNow s;s.standing=b->says.now();
            uint8_t out[link::maxFrame];const std::size_t m=link::writeStanding(out,sizeof out,0,nodeId,s);assert(m);
            ++b->standings;node.said(b->address,s.standing);
        }
        one.holds=node.has() && !std::memcmp(node.board(),one.address,6);two.holds=node.has() && !std::memcmp(node.board(),two.address,6);
    }
};
}

int main() {
    {   // The node alone. With no board it takes the first that speaks, by an Assign or by a standing.
        nodeboard::Choice c;Did did=Did::Moved;
        assert(!c.has() && !c.looks());
        assert(c.assigned(handheld,&did) && did==Did::Took && c.has() && !std::memcmp(c.board(),handheld,6) && c.standing()==link::standingBefore);
        // Its own board's Assign is taken; another's is not, and does not move it.
        assert(c.assigned(handheld,&did) && did==Did::Nothing);
        assert(!c.assigned(board,&did) && did==Did::Nothing && !std::memcmp(c.board(),handheld,6));
        // Another board that is on is an equal: it stays. One that takes all has it.
        assert(c.said(board,link::StandingOn)==Did::Nothing && !std::memcmp(c.board(),handheld,6));
        assert(c.said(board,link::StandingTakeAll)==Did::Moved && !std::memcmp(c.board(),board,6) && c.standing()==link::StandingTakeAll);
        // Now the handheld's Assign is another board's, and a third that takes all is an equal.
        assert(!c.assigned(handheld) && c.said(third,link::StandingTakeAll)==Did::Nothing && c.said(handheld,link::StandingOn)==Did::Nothing);
        // Its own board changes its mind: on is kept as said; off lets the node go at once.
        assert(c.said(board,link::StandingOn)==Did::Nothing && c.standing()==link::StandingOn && c.has());
        assert(c.said(board,link::StandingOff)==Did::LetGo && !c.has());
        // A board that is off is nothing to a node that has none, and a standing takes one that has none.
        assert(c.said(third,link::StandingOff)==Did::Nothing && !c.has());
        assert(c.said(third,link::StandingOn)==Did::Took && !std::memcmp(c.board(),third,6));
        // A standing with no meaning yet weighs as on: it neither takes a node from a board that is on nor loses to one.
        assert(c.said(board,9)==Did::Nothing && c.said(third,9)==Did::Nothing && c.has() && c.standing()==9);
        assert(c.said(board,link::StandingTakeAll)==Did::Moved);
        c.lost();assert(!c.has() && !c.looks());
    }
    {   // Looking. Every eighth visit while it has a board, whatever that board's standing; never with none.
        nodeboard::Choice c;
        for(int i=0;i<20;++i)assert(!c.looks());
        c.kept(handheld);assert(c.has() && c.standing()==link::standingBefore);
        int looked=0;for(int i=1;i<=32;++i)if(c.looks()){++looked;assert(i%nodeboard::lookEvery==0);}
        assert(looked==4 && nodeboard::lookEvery==8);
        // Under a board that takes all it looks as often: a lowering it did not hear is put right only so.
        assert(c.said(handheld,link::StandingTakeAll)==Did::Nothing);
        looked=0;for(int i=1;i<=40;++i)if(c.looks()){++looked;assert(i%nodeboard::lookEvery==0 && c.standing()==link::StandingTakeAll);}
        assert(looked==5);
        // A new board starts the count again.
        assert(c.said(handheld,link::StandingOn)==Did::Nothing);
        for(int i=0;i<5;++i)assert(!c.looks());
        c.lost();c.kept(board);
        for(int i=0;i<7;++i)assert(!c.looks());
        assert(c.looks());
    }
    {   // A board's saying. On, it says nothing to a new node: a node takes a board for on until told.
        standing::Says s;assert(s.now()==link::StandingOn && s.manages());
        assert(!s.hello(nodeId,10) && !s.hello(nodeId,15) && !s.hello(otherNode,3));
        // Take all: each node is told once.
        s.set(link::StandingTakeAll);
        assert(s.hello(nodeId,20) && !s.hello(nodeId,25) && s.hello(otherNode,8) && !s.hello(otherNode,13) && s.told()==2);
        // A node that has restarted has forgotten, and is told again; its clock slipping back a little is not a restart.
        assert(!s.hello(nodeId,22) && s.hello(nodeId,2) && !s.hello(nodeId,7));
        // A change of the setting is told to each at its next Hello.
        s.set(link::StandingOn);assert(s.told()==0 && s.hello(nodeId,12) && !s.hello(nodeId,17) && s.hello(otherNode,18) && s.told()==2);
        // Off: it manages nothing, and says so at every Hello of a node that still comes to it.
        s.set(link::StandingOff);assert(!s.manages() && s.hello(nodeId,22) && s.hello(nodeId,27) && s.hello(nodeId,32));
        assert(!s.hello(nodeId,37,false) && s.hello(otherNode,23,false) && !s.hello(otherNode,28,false));          // To everyone: once, and no more.
        // Looking. A board that takes all answers another's node that is under one that is only on, and no other.
        s.set(link::StandingTakeAll);
        assert(s.looking(nodeId,link::StandingOn,false) && !s.looking(nodeId,link::StandingTakeAll,false));
        assert(!s.hello(nodeId,32));                                // Answered just now: it is not told again with its first Assign here.
        s.set(link::StandingOn);
        assert(!s.looking(otherNode,link::StandingOn,false) && !s.looking(otherNode,link::StandingTakeAll,false));
        // Its own node that has it wrong is put right, either way.
        assert(s.looking(otherNode,link::StandingTakeAll,true) && !s.looking(otherNode,link::StandingOn,true));
        s.set(link::StandingOff);assert(!s.looking(nodeId,link::StandingOn,false) && !s.looking(nodeId,link::StandingOn,true));
        {   // A lowering the node did not hear. It holds take all, the board is on and holds it as told: nothing more
            // is said at a Hello, and the node's next look, which says what it holds, is answered by its own board.
            standing::Says b;nodeboard::Choice n;b.set(link::StandingTakeAll);
            assert(b.hello(nodeId,5) && n.said(handheld,link::StandingTakeAll)==Did::Took);
            b.set(link::StandingOn);assert(b.hello(nodeId,7));                       // Said, and lost on the air.
            int put=0;
            for(int visit=0;visit<3*nodeboard::lookEvery;++visit) {
                assert(!b.hello(nodeId,9u+2u*visit));
                if(n.looks() && b.looking(nodeId,n.standing(),true)){assert(n.said(handheld,b.now())==Did::Nothing);++put;}
            }
            assert(put==1 && n.standing()==link::StandingOn && n.has());
        }
        {   // The switch. The first setting is taken as it is; to on at once; to take all or off after three seconds' rest.
            standing::Says b;standing::Switch w;
            assert(!w.step(link::StandingOn,0,b) && b.now()==link::StandingOn);
            standing::Says left;standing::Switch again;assert(again.step(link::StandingOff,0,left) && !left.manages());      // Left off: off from the first turn.
            assert(!w.step(link::StandingTakeAll,1000,b) && !w.step(link::StandingTakeAll,3900,b) && w.step(link::StandingTakeAll,4000,b) && b.now()==link::StandingTakeAll);
            assert(w.step(link::StandingOn,4100,b) && b.now()==link::StandingOn);                                              // Lowered to on at once.
            // A slip on NODES, taken back within the three seconds: never off, and no node is told.
            assert(!w.step(link::StandingOff,5000,b) && !w.step(link::StandingOff,7900,b) && !w.step(link::StandingOn,8000,b) && b.now()==link::StandingOn);
            assert(!w.step(link::StandingOff,9000,b) && w.step(link::StandingOff,12000,b) && !b.manages());
            assert(w.step(link::StandingOn,12100,b) && b.manages());                                                           // On again at once: it takes nobody's nodes.
            // The rest is counted from the last change of the switch: take all asked at 20 s, off at 22 s, and at 23.5 s
            // neither is in force; off is at 25 s.
            assert(!w.step(link::StandingTakeAll,20000,b) && !w.step(link::StandingOff,22000,b) && !w.step(link::StandingOff,23500,b) && b.now()==link::StandingOn);
            assert(w.step(link::StandingOff,25000,b) && !b.manages() && w.step(link::StandingOn,25100,b));
            // Round through take all to off, each a moment: neither is taken up.
            assert(!w.step(link::StandingTakeAll,13000,b) && !w.step(link::StandingOff,13500,b) && !w.step(link::StandingOn,14000,b) && b.now()==link::StandingOn);
        }
        // More nodes than it holds: the oldest telling is forgotten and told again, and nothing is written past the end.
        standing::Says many;many.set(link::StandingTakeAll);
        for(unsigned i=0;i<standing::Says::most+10;++i){const uint8_t id[3]{1,static_cast<uint8_t>(i>>8),static_cast<uint8_t>(i)};assert(many.hello(id,10));}
        const uint8_t first[3]{1,0,0},last[3]{1,0,static_cast<uint8_t>(standing::Says::most+9)};
        assert(many.told()==standing::Says::most && many.hello(first,15) && !many.hello(last,15));
    }
    {   // One node, a handheld that is on and a board that takes all. The handheld answers first and has it.
        Board a{handheld},b{board};b.says.set(link::StandingTakeAll);
        Air air;
        air.answer(a,true);assert(air.node.has() && !std::memcmp(air.node.board(),handheld,6) && a.standings==0);   // On says nothing.
        // The board hears nothing of it until it looks, on the eighth visit, and then has it.
        int visits=0;
        while(std::memcmp(air.node.board(),board,6)){air.visit(a,b);++visits;assert(visits<=nodeboard::lookEvery);}
        assert(visits==nodeboard::lookEvery && air.looks==1 && b.standings==1 && b.holds && !a.holds);
        // From then on it is the board's. It goes on looking, saying what it holds, and no one answers: its own
        // board because the node has it right, the handheld because it stands lower. A hundred visits say no standing twice.
        for(int i=0;i<100;++i)air.visit(a,b);
        assert(air.looks==1+100/nodeboard::lookEvery && b.standings==1 && a.standings==0 && b.holds && a.assigns==1u+nodeboard::lookEvery);
        // The board is set to on: told at its next Hello, and the node stays, the two now equals.
        b.says.set(link::StandingOn);
        for(int i=0;i<40;++i)air.visit(a,b);
        assert(b.standings==2 && b.holds && air.node.standing()==link::StandingOn && air.looks==1+140/nodeboard::lookEvery && a.standings==0);   // It looks again, and no one answers.
        // The board is switched off: it says so at the next Hello, the node lets go, and the handheld has it at the visit after.
        b.says.set(link::StandingOff);
        air.visit(a,b);assert(!air.node.has() && b.standings==3);
        air.visit(a,b);assert(a.holds && !b.holds && b.standings==3);
        // Back to take all: the handheld's node looks, and the board has it again within eight visits.
        b.says.set(link::StandingTakeAll);
        visits=0;while(!b.holds){air.visit(a,b);++visits;assert(visits<=nodeboard::lookEvery);}
        assert(b.standings==4);
    }
    {   // Both answer a node that has no one, the board first: the handheld's later Assign does not take it back.
        Board a{handheld},b{board};b.says.set(link::StandingTakeAll);
        Air air;
        air.answer(b,true);air.answer(a,true);
        assert(!std::memcmp(air.node.board(),board,6) && a.assigns==1);
        // And the handheld first: the board's standing moves it before its Assign arrives.
        Air again;Board c{handheld},d{board};d.says.set(link::StandingTakeAll);
        again.answer(c,true);again.answer(d,true);
        assert(!std::memcmp(again.node.board(),board,6));
        // Two handhelds that are both on: whichever has it keeps it, however long they both listen.
        Board e{handheld},f{third};Air two;
        two.answer(e,true);
        for(int i=0;i<60;++i)two.visit(e,f);
        assert(e.holds && !f.holds && e.standings==0 && f.standings==0 && two.looks==7);
    }
    std::printf("node board choice: a node with none, with one, between equals and under a higher board; looking every eighth visit; a board's saying kept to once; one node between a handheld and a board passed\n");
}
