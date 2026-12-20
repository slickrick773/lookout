// SETTINGS > UPLOADS on the board: the keys file read and changed in the card's own task, at
// the page's asking (src/upload_settings_app.h). Included by main.cpp after upload_run.h.
//
// The file stays on the card. A change is written whole to `lookout_upload.tmp` and read back byte
// for byte; then the file steps aside to `lookout_upload.old`, the new one takes its name and the
// old one goes (src/upload_plan.h, where the desk cuts the power at every step). What is on the
// card is read whole or not at all: a short read is a failure, never a shorter file to save again.
// Nothing it reads or writes is printed: the serial port says how many fields are there.
#pragma once
#include "upload_settings_app.h"

namespace uploadkeys {
namespace up=lookout::upload;
using Card=lookout::UploadSettingsApp::Card;
enum class Op : uint8_t {None,Read,Write};
static std::atomic<Op> op{Op::None};
static std::atomic<bool> answered{false};
static up::KeyEdits* edits=nullptr;            // In PSRAM, from the page's SAVE to the write's end.
static Card result=Card::Failed;
static up::KeyStatus status{};

static void wipe(void* at,size_t bytes) {volatile char* p=static_cast<volatile char*>(at);for(size_t i=0;i<bytes;++i)p[i]=0;}
static unsigned fields(const up::KeyStatus& s) {unsigned n=0;for(bool b:s.present)n+=b;return n;}

// The card task's side.
static void cardService() {
    const Op now=op.load();
    if(now==Op::None)return;
    struct Work {char in[up::keysFileLongest];char out[up::keysFileLongest];up::Keys keys;};
    auto* w=static_cast<Work*>(heap_caps_calloc(1,sizeof(Work),MALLOC_CAP_SPIRAM));
    Card r=Card::Failed;up::KeyStatus s{};size_t length=0;
    if(!w) r=Card::Failed;
    else if(!matchlog::Sink::mount()) r=Card::NoCard;
    else {
        // What the file says now. A missing file is no error: SAVE makes one.
        uploads::KeysDisk disk;const up::KeysFile from=disk.source();
        int n=0;bool readable=from!=up::KeysFile::Error,tooLong=false;
        if(readable && from!=up::KeysFile::None) {
            File f=SD.open(disk.name(from));
            if(!f)readable=false;
            else {tooLong=f.size()>=sizeof w->in;f.close();}
            if(readable && !tooLong){n=disk.read(from,w->in,sizeof w->in-1);readable=n>=0;if(!readable)n=0;}
        }
        if(!readable)r=Card::Failed;
        else if(tooLong)r=Card::TooLong;
        else if(now==Op::Read) {
            up::parseKeys(w->in,static_cast<size_t>(n),w->keys);s=up::KeyStatus::of(w->keys);
            r=from!=up::KeysFile::None?Card::Ready:Card::NoFile;
        } else if(!edits) r=Card::Failed;
        else if(!(length=up::rewriteKeys(w->in,static_cast<size_t>(n),*edits,w->out,sizeof w->out))) r=Card::TooLong;
        else {
            // `in` has been read into `out` by now, and is the room the new file is read back into.
            const bool ok=disk.source()==from && up::replaceKeys(disk,w->out,length,w->in,sizeof w->in);
            if(ok){up::parseKeys(w->out,length,w->keys);s=up::KeyStatus::of(w->keys);}
            r=ok?Card::Saved:Card::Failed;
        }
    }
    if(w){wipe(w,sizeof *w);heap_caps_free(w);}
    if(edits){edits->wipe();heap_caps_free(edits);edits=nullptr;}
    result=r;status=s;
    Serial.printf("UPLOADS,keys_%s=%d,fields=%u,bytes=%u\n",now==Op::Read?"read":"saved",int(r),fields(s),unsigned(length));
    op.store(Op::None);answered.store(true);
}

// The UI loop's side: pass on what the page asks for, and give it the answer.
static void step() {
    auto& page=theScreen().uploadSettings();
    static uint32_t statusAsked=0,saveAsked=0;static Op waiting=Op::None;
    if(answered.load()) {
        answered.store(false);
        if(waiting==Op::Write)page.saved(result,status);
        else if(result==Card::Ready)page.status(status);
        else page.status(result);
        status={};waiting=Op::None;
    }
    if(waiting!=Op::None || op.load()!=Op::None)return;
    if(page.wantsSave()!=saveAsked) {
        saveAsked=page.wantsSave();
        void* room=heap_caps_calloc(1,sizeof(up::KeyEdits),MALLOC_CAP_SPIRAM);
        if(!room){page.saved(Card::Failed);return;}
        edits=new(room) up::KeyEdits(page.edits());
        waiting=Op::Write;op.store(Op::Write);
    } else if(page.wantsStatus()!=statusAsked) {
        statusAsked=page.wantsStatus();
        waiting=Op::Read;op.store(Op::Read);
    }
}
}
