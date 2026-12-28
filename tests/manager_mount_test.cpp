// A card put in late, pulled or swapped on a board that owns its slot (src/manager_mount.h): when the card's
// task looks for a card, when it takes one for lost, and how another task uses the card without it being
// unmounted under it.
#include "manager_mount.h"
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <thread>
#include <vector>
using lookout::manager::CardGate;
using lookout::manager::CardWatch;
using Do=CardWatch::Do;
int main() {
    {   // No card at a start: looked for at once, then one, two and four seconds on, and every five after.
        CardWatch w;uint32_t now=500;
        assert(w.next(now)==Do::Mount && !w.usable() && !w.error());
        w.mountFailed(now);assert(!w.error());                                  // Never seen: no card, not an error.
        const uint32_t waits[]={1000,2000,4000,5000,5000,5000};
        for(const uint32_t wait:waits) {
            assert(w.waitMs()==wait && w.next(now+wait-1)==Do::Nothing && w.next(now+wait)==Do::Mount);
            now+=wait;w.mountFailed(now);
        }
        assert(w.counts().attempts==7 && !w.counts().mounts && !w.usable());
        // Put in late: mounted at the next look, and usable.
        now+=5000;assert(w.next(now)==Do::Mount);w.mounted(now);
        assert(w.usable() && w.mountedNow() && !w.error() && w.counts().mounts==1 && w.next(now)==Do::Nothing);
    }
    {   // A card nothing is written to is asked every two seconds; one ask unanswered is not a card gone, two are.
        CardWatch w;w.mounted(0);
        assert(w.next(1999)==Do::Nothing && w.next(2000)==Do::Ask);
        w.asked(true,2000);assert(w.usable() && w.next(3999)==Do::Nothing && w.next(4000)==Do::Ask);
        w.asked(false,4000);assert(w.usable() && w.next(4000)==Do::Nothing && w.next(6000)==Do::Ask);
        w.asked(true,6000);assert(w.usable());                                  // It answered again: the count begins again.
        w.asked(false,8000);w.asked(false,10000);
        assert(!w.usable() && w.mountedNow() && w.next(10000)==Do::LetGo && w.loss().by()==CardWatch::asker);
        assert(w.counts().asks==5 && w.counts().unanswered==3 && w.counts().lostToAsk==1 && !w.counts().lostToWrite);
        // Let go: looked for again at once; not there, so an error (it was in), and then by the backoff.
        w.letGo();assert(!w.mountedNow() && !w.error() && w.next(10001)==Do::Mount);
        w.mountFailed(10001);assert(w.error() && w.next(11000)==Do::Nothing && w.next(11001)==Do::Mount);
        w.mounted(11001);assert(!w.error() && w.usable() && w.counts().mounts==2);   // The same card back, or another.
    }
    {   // A write the card took puts the asking off; a write it refused loses it for every writer, at once.
        CardWatch w;w.mounted(0);
        w.took(1,1500);assert(w.next(2000)==Do::Nothing && w.next(3499)==Do::Nothing && w.next(3500)==Do::Ask);
        w.refused(2,14,5);assert(!w.usable() && w.error() && w.next(3500)==Do::LetGo);
        w.refused(3,9,6);                                                        // Another writer finds out too: the first is the one remembered.
        assert(w.loss().by()==2 && w.loss().stage()==14 && w.loss().error()==5 && w.loss().cause()==14005 && w.counts().lostToWrite==1);
        w.asked(false,3600);w.asked(false,3700);assert(w.counts().lostToAsk==0);  // Lost already: not lost twice.
        w.letGo();w.refused(1,1,1);assert(w.counts().lostToWrite==1);            // Nothing mounted: nothing to lose.
        assert(w.error() && w.next(3700)==Do::Mount);                            // Still an error: the refused writer has not written since.
        w.mounted(3700);                                                         // A new mount is a new start for every writer.
        assert(w.usable() && !w.error() && !w.loss().lost() && w.next(5699)==Do::Nothing && w.next(5700)==Do::Ask);
    }
    {   // A file that cannot be begun on a card that is in: an error shown, the card kept; gone when that writer writes.
        CardWatch w;w.notBegun(3);assert(!w.error());                            // No card: nothing to be wrong with.
        w.mounted(0);w.notBegun(3);
        assert(w.error() && w.usable() && w.next(100)==Do::Nothing);
        w.took(1,200);assert(w.error());                                         // Another writer's write does not clear it.
        w.took(3,300);assert(!w.error());
    }
    {   // The gate: shut until a card is mounted, each mount counted, and nobody let in once it is shut.
        CardGate g;
        assert(!g.isOpen() && !g.enter() && g.empty() && g.generation()==0);
        g.opened();assert(g.isOpen() && g.generation()==1 && g.enter() && !g.empty());
        g.shut();assert(!g.enter() && !g.empty());                               // One is still in: the card may not be unmounted yet.
        g.leave();assert(g.empty());
        g.opened();assert(g.generation()==2 && g.enter());g.leave();
    }
    {   // What is read once from each card (the map packs): read again at every mount, and only from inside the gate.
        using lookout::manager::CardRead;
        CardGate g;CardRead packs;unsigned looks=0;
        // The task's turn, as the board's loop makes it: stale and able to get in, it reads and says from which mount.
        const auto turn=[&] {
            if(!packs.stale(g.generation()) || !g.enter())return false;
            ++looks;packs.readFrom(g.generation());g.leave();
            return true;
        };
        assert(!packs.stale(g.generation()) && !turn() && looks==0);              // No card at a start: nothing to read, and nothing read.
        g.opened();                                                              // A card put in late.
        assert(packs.stale(g.generation()) && turn() && looks==1 && packs.from()==1);
        assert(!turn() && !turn() && looks==1);                                  // Once for the mount, however many turns.
        g.shut();assert(!turn() && looks==1 && packs.from()==1);                 // Pulled: what was read stays, and nothing is asked of a card that is out.
        g.opened();assert(turn() && looks==2 && packs.from()==2);                // Another card, or the same put back: read again.
        // Mounted and lost again before the task's turn came: it could not get in, keeps what it has, and reads at the mount after.
        g.shut();g.opened();g.shut();
        assert(packs.stale(g.generation()) && !turn() && looks==2 && packs.from()==2);
        g.opened();assert(turn() && looks==3 && packs.from()==4 && packs.reads()==3);
    }
    {   // A read the card cut short while still in (an open it refused) is not that mount's read: tried again a
        // few times, spaced, and then left as it is until another mount, so a bad card cannot hold the loop.
        using lookout::manager::CardRead;
        assert(CardRead::absent(ENOENT) && CardRead::absent(ENOTDIR) && !CardRead::absent(EIO) && !CardRead::absent(ENODEV) && !CardRead::absent(0));
        CardRead packs;uint32_t now=10000;
        assert(!packs.due(0,now));                                               // Before any mount: nothing to read.
        assert(packs.due(1,now));packs.cutShort(1,now);                          // The first read of mount 1, cut short.
        assert(packs.stale(1) && packs.from()==0 && packs.reads()==0 && !packs.givenUp(1));
        unsigned tries=1;
        for(uint32_t turn=0;turn<100000;turn+=10) {                              // The loop's turns for a hundred seconds, the card refusing every time.
            if(!packs.due(1,now+turn))continue;
            assert(turn>=tries*CardRead::retryMs-10);                            // Never sooner than the wait after the last.
            packs.cutShort(1,now+turn);++tries;
        }
        assert(tries==1+CardRead::retriesMost && packs.givenUp(1) && packs.cut()==tries && packs.reads()==0 && packs.stale(1));
        assert(!packs.due(1,now+10000000));                                      // Given up for this mount, however long.
        assert(packs.due(2,now+100000) && !packs.givenUp(2));                    // Another mount is another read, at once.
        packs.cutShort(2,now+100000);
        assert(!packs.due(2,now+100000+CardRead::retryMs-1) && packs.due(2,now+100000+CardRead::retryMs));
        packs.readFrom(2);                                                       // The second try read it whole.
        assert(!packs.due(2,now+200000) && !packs.stale(2) && !packs.givenUp(2) && packs.from()==2 && packs.reads()==1);
        // Left because the card went: nothing is recorded, nothing counted, and the next mount is read at once.
        assert(packs.due(3,now+200000) && packs.due(3,now+200001) && packs.due(4,now+200002));
        packs.readFrom(4);assert(packs.from()==4 && packs.reads()==2 && packs.cut()==tries+1);
    }
    {   // Four tasks using the card while it comes and goes: none is ever in with the card unmounted.
        CardGate g;std::atomic<bool> mounted{false},stop{false};std::atomic<uint32_t> visits{0},wrong{0};
        std::vector<std::thread> users;
        for(int i=0;i<4;++i)users.emplace_back([&] {
            while(!stop.load()) {
                if(!g.enter()){std::this_thread::yield();continue;}
                if(!mounted.load())wrong.fetch_add(1);
                for(volatile int spin=0;spin<50;++spin){}
                if(!mounted.load())wrong.fetch_add(1);
                visits.fetch_add(1);g.leave();
            }
        });
        for(int cycle=0;cycle<3000;++cycle) {
            mounted.store(true);g.opened();
            for(volatile int spin=0;spin<200;++spin){}
            g.shut();while(!g.empty())std::this_thread::yield();
            mounted.store(false);
        }
        stop.store(true);for(auto& t:users)t.join();
        assert(!wrong.load() && g.generation()==3000);
        std::printf("manager mount: %lu visits by four tasks over 3000 mounts, none with the card out\n",static_cast<unsigned long>(visits.load()));
    }
    std::puts("manager mount: looked for by the backoff, lost to a refused write or two asks unanswered, the gate, a read for each mount and a cut one tried again: pass");
    return 0;
}
