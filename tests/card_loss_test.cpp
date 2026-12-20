// Five writers and a card that stops answering: how many commands reach the dead card before
// the mount is given up, with and without the shared mark (src/card_loss.h).
#include "card_loss.h"
#include "mount_backoff.h"
#include <cassert>
#include <cstdio>
// A stand-in for the handheld's writers: each write is one command to the card; on a failure
// the writer tries its file again (close and reopen: two more commands), as the product's do.
struct Card {bool answers=true,mounted=true;unsigned commandsWhileDead=0;
    bool command() {if(!answers)++commandsWhileDead;return answers;}};
struct Writer {
    Card& card;lookout::CardLoss* loss;unsigned slot;bool dead=false;
    bool write() {
        if(loss && loss->lost())return false;
        if(!card.mounted || dead)return false;
        if(card.command())return true;
        dead=true;if(loss)loss->failed(slot,10,5);
        return false;
    }
    // The first writer to try its file again gives the mount up for all of them (one command,
    // the unmount's own), and counts that it did.
    static inline unsigned settled=0;
    void restart() {
        if(loss && loss->lost()){card.mounted=false;card.command();loss->givenUp();++settled;return;}
        if(!card.mounted)return;
        card.command();card.command();
    }
};
static unsigned pull(bool shared) {
    Card card;lookout::CardLoss loss;lookout::MountBackoff retry;
    Writer writers[5]={{card,shared?&loss:nullptr,0},{card,shared?&loss:nullptr,1},{card,shared?&loss:nullptr,2},{card,shared?&loss:nullptr,3},{card,shared?&loss:nullptr,4}};
    for(Writer& w:writers)assert(w.write());
    card.answers=false;                                   // Pulled.
    Writer::settled=0;
    for(int pass=0;pass<3 && card.mounted;++pass) {       // The card task's loop.
        for(Writer& w:writers) {
            if(w.write())continue;
            if(shared && loss.lost())assert(loss.by()==0 && loss.stage()==10 && loss.error()==5 && loss.cause()==10005);
            w.restart();
        }
        if(!shared && pass==2)card.mounted=false;
    }
    if(shared){assert(Writer::settled==1 && !card.mounted);retry.failed(1000);}   // An empty slot: the spaced-out retries start.
    if(shared) {
        // After the loss the next try asks the short question first, a second later.
        assert(!loss.lost() && retry.askFirst() && !retry.due(1500) && retry.due(2000));
        for(Writer& w:writers)assert(!w.write());         // No mount: nothing sent.
    }
    return card.commandsWhileDead;
}
int main() {
    const unsigned each=pull(false),together=pull(true);
    assert(together==2);                                  // The write that found out, and the unmount.
    assert(each>=15);
    // A second writer failing in the same pass does not take the first one's place.
    lookout::CardLoss loss;loss.failed(3,9,5);loss.failed(1,11,28);assert(loss.lost() && loss.by()==3 && loss.stage()==9 && loss.error()==5 && loss.cause()==9005);
    loss.givenUp();assert(!loss.lost());
    std::printf("card loss: %u commands to a dead card with each writer finding out, %u with the shared mark\n",each,together);
}
