#pragma once
#include "section_app.h"
#include "time_zone.h"
#include "card_folders.h"
#include "drive_summary.h"
#include "drive_track_page.h"
#include "alert_family.h"
#include "recon_data.h"
#include <cstring>
#include <ctime>
namespace lookout {
// The FILES section: what Lookout has written to the card.
//
//   FILES   scrolling list, newest first: name and size, and how many there are in all.
//   a file  name, size, what kind it is, whether it is being written now; DELETE, which asks.
//           A recording that is closed also has SEND, which asks: that one file to the services.
//   DELETE OLD LOGS, which asks: every log (alerts, scan journals, coverage, nodes, clients, channels)
//           that is not being written now (old_logs.h). Recordings (the wardriving files) and captures
//           are the owner's and are never deleted this way.
//   a drive what it came to: when, how long and how far, what was met, how many alerts, and whether
//           the card gave trouble. FILES opens its folder. The figures come from the drive's own
//           small file, or, for a drive without one, from reading its two files through.
//           SEND there sends that drive; SELECT under the list ticks several; SEND appears once one is ticked.
//           TRACK draws the way driven with a mark where each thing on the alert list was loudest
//           (drive_route.h says which). A mark opens what it was; LIST has them one under another.
//           CLOSER on its map goes in to where the cameras are marked, a tap on the map moves it, and
//           WHOLE goes back out. Where it was moved to is kept until a drive is opened from the list.
//   UPLOAD  a third tab, and the same page from SETTINGS without the tabs: for each service, how many
//           recordings are due; WI-FI + KEYS, which the host opens; SEND ALL, which asks and says
//           how many. A service SEND ALL leaves out shows how many it has had, not DUE. Nothing
//           is sent by itself. The product does the sending and says how it goes (uploads()): it
//           restarts with the radios' scanning off, sends, and restarts again. CANCEL ends a run.
//           A board that stays up instead says so in what it hands over (Uploads::stays), and the page
//           then says what that board gives up while it sends.
//
// The product reads the card and hands the list over (list()); this page shows it, and asks for
// things by setting what the product then reads: a fresh list each time the page is opened
// (wantsList()), and one file to delete (wantsDelete()). It touches no card itself.
class FilesApp final : public SectionApp {
public:
    enum Page : uint32_t {Files=1,File,Remove,Purge,Upload,Send,SendOne,Drive,Track,Marks,Mark,Pick,SendDrive,SendPicked};
    static constexpr std::size_t mostPicked=32;     // Drives in one SEND.
    static constexpr std::size_t most=maxRows;
    struct Entry {
        char name[32];uint32_t bytes;
        bool open;               // Being written now: it cannot be deleted.
        std::time_t modified=0;
        bool directory=false;
    };
    // FAT on a handheld without wall time starts on 1980-01-01.
    static std::time_t cardTime(std::time_t stamp) {return stamp>=315619200?stamp:0;}
    static bool newer(const Entry& a,const Entry& b) {
        if(a.directory!=b.directory)return a.directory;
        return a.modified!=b.modified?a.modified>b.modified:std::strcmp(a.name,b.name)>0;
    }
    struct Listing {
        bool drives=false;
        char folder[80]{};
        char csv[32]{},track[32]{};
        Entry after{};
        bool focused() const {return csv[0] || track[0];}
        bool accepts(const Entry& file) const {
            if(focused())return !std::strcmp(file.name,csv) || !std::strcmp(file.name,track);
            return (!drives || folder[0] || isDriveFile(file.name)) && (!after.name[0] || newer(after,file));
        }
    };
    // OpenKeys: for the host, the page with the network and the keys; plus a service's number, at that service's key.
    enum : skateboard::Action {Older=600,Newest=601,OpenKeys=0xFFFFF110u};
    static void keepNewest(Entry* entries,std::size_t& count,const Entry& next) {
        auto pos=std::lower_bound(entries,entries+count,next,newer);
        if(pos==entries+most)return;
        if(count<most)++count;
        std::move_backward(pos,entries+count-1,entries+count);
        *pos=next;
    }

    // What the product knows about sending recordings to the services, as counts and states only.
    struct Uploads {
        enum State : uint8_t {Unknown,Idle,Starting,Joining,Sending,Finishing,Resting};   // Resting: a board that stays up, back with its nodes between two spells on the network.
        enum Ended : uint8_t {Never,Done,NoKeysFile,NoNetworkName,NotJoined,Recording,NoCard,NoMemory,DriveUnavailable,RadioBusy};
        struct Service {
            bool key=false,described=false;     // A key in the keys file; a description to send by.
            uint16_t due=0,sent=0,refused=0;    // Recordings on the card, by their marks.
            bool stopped=false;                 // The last run stopped asking this service (key or allowance).
            bool sendAll=true;                  // SEND ALL sends to it; otherwise only SEND on named drives does.
            uint16_t ran=0;                     // Drives it has taken in the run going on.
        };
        static constexpr std::size_t services=3;
        static constexpr const char* names[services]={"WIGLE","WARDRIFT","WDG WARS"};
        State state=Unknown;Ended ended=Never;
        bool network=false;                     // A network name in the keys file.
        uint16_t job=0,jobs=0;                  // While sending: which drive of how many.
        uint8_t to=services;                    // While sending: to which service; `services` for none.
        enum Phase : uint8_t {Moving,Packing,Waiting};
        Phase phase=Moving;                     // What is being done there: sent, packed before that, or the answer waited for.
        uint8_t percent=0;                      // Of the one being sent.
        uint16_t sentNow=0,askedNow=0;          // The last run: drives sent to every service they were due at, of how many.
        // A board that stays up while it sends (the 4.3" board, which has one radio and its nodes on it): nothing
        // restarts, the node link is put aside meanwhile, and the page is not left while a run is on.
        bool stays=false;
        Service service[services];
        bool busy() const {return state>=Starting;}
        unsigned due() const {unsigned n=0;for(const auto& s:service)if(s.key && s.described && s.sendAll)n+=s.due;return n;}
        // How many recordings SEND ALL would send: the most any one service it sends to is owed.
        unsigned recordings() const {unsigned n=0;for(const auto& s:service)if(s.key && s.described && s.sendAll && s.due>n)n=s.due;return n;}
    };

    // How far the product is with the drive the page asks about (wantsDrive()).
    struct DriveFacts {
        enum State : uint8_t {Waiting,Reading,Ready,BeingRecorded,NoFiles,NoCard,Failed,NoMemory};   // NoMemory: no room to read its files; its own small file's figures stay.
        State state=Waiting;uint8_t percent=0;      // Percent of its files, while Reading.
        drives::Summary summary;
        const drives::Route* route=nullptr;         // Where it went, as far as it has been read. The product keeps it.
        bool whole=false;                           // Both files have been read into it.
    };
    // The list the marks are from, by number: its words, what each maker makes (alert_family.h), and
    // whether the settings let an entry be told. Without it the page has the way driven and no marks.
    struct MarkWords {
        const recon::Watchlist* list=nullptr;const uint8_t* kinds=nullptr;std::size_t kindCount=0;
        bool (*told)(const void*,uint16_t)=nullptr;const void* who=nullptr;
    };
    void markWords(const MarkWords& words) {words_=words;}
    // TIME ZONE, by its id (time_zone.h). True when it changed, and with it every time here.
    bool timeZone(uint8_t id) {if(zone_==id)return false;zone_=id;rebuild();return true;}
    // The TRACK page's drawing is laid out for the text it is painted with, which goes by the whole
    // screen and not by what a bar leaves of it. Call it after resized(); alone, the page is the screen.
    void screen(skateboard::Size whole) {screen_=whole;rebuild();}

    FilesApp(skateboard::Input& input,skateboard::Size size):SectionApp(input,size) {start();}
    void uploads(const Uploads& now) {
        uploads_=now;if(keysSaved_)forgive();
        dueKnown_=now.state==Uploads::Idle;if(current_==Upload || current_==Send || current_==File || current_==Files || current_==Drive || current_==Pick)rebuild();}
    // Moves each time the owner has said SEND. The product starts a run for each move.
    uint32_t wantsUpload() const {return uploadAsked_;}
    // The one recording the last SEND was for, or an empty name for all that are due.
    const char* uploadFile() const {return uploadFile_;}
    // The drives the last SEND was for when several were ticked, by number; none otherwise.
    const uint16_t* uploadDrives() const {return picked_.data();}
    std::size_t uploadDriveCount() const {return sendPicked_?pickedCount_:0;}
    bool uploadFromDrive() const {return uploadFromDrive_;}
    // Moves each time the owner has said CANCEL during a run.
    uint32_t wantsCancel() const {return cancelAsked_;}
    void enableFolders() {folderMode_=true;}
    void open(bool recordingsOnly=false) {
        current_=Files;purgedTold_=false;scroll()=0;fromDrive_=false;alone_=false;
        if(recordingsOnly!=query_.drives || query_.after.name[0] || query_.focused())clearListing();
        query_={};query_.drives=recordingsOnly;
        if(folderMode_){clearListing();std::snprintf(query_.folder,sizeof query_.folder,"%s",recordingsOnly?folders::drives:folders::home);}
        ++asked_;rebuild();
    }
    void openRecordings() {open(true);}
    void openSaved(int csv,int track) {
        open(true);
        const int id=std::max(csv,track);
        if(folderMode_ && id>=folders::firstFolderId){folders::driveDir(query_.folder,sizeof query_.folder,id-folders::firstFolderId);clearListing();rebuild();return;}
        query_.folder[0]=0;
        if(csv>=0)std::snprintf(query_.csv,sizeof query_.csv,"lookout_wardrive_%03d.csv",csv);
        if(track>=0)std::snprintf(query_.track,sizeof query_.track,"lookout_track_%03d.gpx",track);
        clearListing();rebuild();
    }
    const Listing& listing() const {return query_;}
    // The drive whose figures are wanted, or -1: nothing need be read any more. The number beside
    // it moves each time a drive is opened, so the same drive opened again is read again.
    int wantsDrive() const {return onDrive()?drive_:-1;}
    // With it: whether its files are wanted read for the TRACK page, though its figures are known.
    bool wantsTrack() const {return trackWanted_;}
    uint32_t driveAsked() const {return driveAsked_;}
    void driveFacts(const DriveFacts& facts) {facts_=facts;if(driveRead())track_.read(facts_.route);if(onDrive())rebuild();}
    std::size_t markCount() const {return markCount_;}
    const TrackPage& trackPage() const {return track_;}
    // A map for the TRACK page to lie on (drive_track_page.h), or none; the page is laid out again. Asked for while
    // trackMapWanted(): the drive is read through and its page is TRACK, or one of its marks' that leads back there. Until then the way
    // grows on the plain ground.
    bool trackMapWanted() const {return (current_==Track || current_==Marks || current_==Mark) && driveRead() && facts_.route && facts_.route->any;}
    void trackMap(manager::MapTrail* drawing,manager::Squares* squares,int text=1) {track_.map(drawing,squares,text);if(current_==Track)rebuild();}
    // TRACK's map is one place to touch however large it is, so where the finger came down is kept. One that slid along it moves nothing.
    skateboard::Action dispatch(skateboard::PointerEvent event,bool ready) override {
        const skateboard::Point at{event.point.x-origin().x,event.point.y-origin().y};
        if(event.phase==skateboard::PointerPhase::Down){touched_=at;early_=track_.turning();}
        const auto action=SectionApp::dispatch(event,ready);
        // The kit gives back a tap made while a frame was drawn. A button is where it was; a place on the map, or a match, is not.
        if(early_ && current_==Track && action>=TrackPage::MarkBase && action<=TrackPage::Move && action!=TrackPage::Closer)return 0;
        return action==TrackPage::Move && std::max(std::abs(at.x-touched_.x),std::abs(at.y-touched_.y))>slidPixels?0:action;
    }
    // The kit asks this between frames only, so what CLOSER or a tap on the map changed is on the glass.
    bool tick(uint32_t nowMs) override {track_.turned();return SectionApp::tick(nowMs);}
    // The open drive's files have been read through, and nothing more of the card or its memory is wanted for it.
    bool driveRead() const {return onDrive() && facts_.state==DriveFacts::Ready && facts_.whole;}
    bool recordingsOnly() const {return query_.drives;}
    // Straight to the UPLOAD tab: where the board starts when it has restarted to send.
    // `alone`: from SETTINGS, without the tabs of FILES; its back arrow leads out.
    void openUploads(bool alone=false) {open();alone_=alone;current_=Upload;recount();rebuild();}
    // Count again what is due: the page was opened, or the keys may have changed.
    void recount() {++countAsked_;}
    uint32_t wantsCount() const {return countAsked_;}
    // What the last count came to, while nothing has happened since that would change it.
    const Uploads& uploadsNow() const {return uploads_;}
    bool dueKnown() const {return dueKnown_;}
    void dueChanged() {dueKnown_=false;}
    // New details are on the card, so what stopped the last run for want of them says nothing now.
    // Until the board restarts, as it does for every run.
    void keysSaved() {keysSaved_=true;forgive();rebuild();}
    bool sendRecording(const char* name) {
        if(uploads_.busy() || std::strlen(name)>=sizeof uploadFile_ || !sendableName(name))return false;
        openUploads();
        requestUpload(name);
        uploadFromDrive_=true;
        rebuild();
        return true;
    }
    Page page() const {return current_;}
    // The newest `count` files (at most `most`), newest first; how many there are on the card in
    // all and their size together; and whether the card could be read at all.
    void list(const Entry* entries,std::size_t count,std::size_t total,uint32_t totalKilobytes,bool card,bool readError=false) {
        readError_=readError;
        count_=std::min(count,most);total_=total;totalKilobytes_=totalKilobytes;card_=card;listed_=true;
        for(std::size_t i=0;i<count_;++i)entries_[i]=entries[i];
        if((current_==File || current_==Remove || current_==SendOne) && (selected_>=count_ || std::strcmp(entries_[selected_].name,shown_)))current_=Files;   // The file that was open is gone, or moved.
        rebuild();
    }
    std::size_t count() const {return count_;}
    static bool isDriveFile(const char* name) {return sendableName(name) || !std::strncmp(name,"lookout_track_",14);}
    // Moves each time a fresh list is wanted.
    uint32_t wantsList() const {return asked_;}
    // The name of a file to delete, or null. The product deletes it, calls deleted(), and lists again.
    const char* wantsDelete() const {return deleting_[0]?deleting_:nullptr;}
    void deleted() {deleting_[0]=0;++asked_;}
    // Whether the old logs are to be deleted. The product deletes them, says how many with
    // purged(), and lists again.
    bool wantsPurge() const {return purging_;}
    void purged(unsigned count) {purging_=false;purgedCount_=count;purgedTold_=true;++asked_;rebuild();}

protected:
    uint32_t pageId() const override {return current_;}
    bool first() const override {return (current_==Files && (!folderMode_ || !std::strcmp(query_.folder,folders::home))) || current_==Upload;}
    Kind kind() const override {return current_==Track?Kind::Custom:current_==File || current_==Drive || current_==Mark?Kind::Detail:current_==Remove || current_==Purge || current_==Send || current_==SendOne || current_==SendDrive || current_==SendPicked?Kind::Dialog:Kind::List;}
    const char* sizeText(uint32_t bytes) {
        return bytes>=1000000?text("%lu.%lu MB",static_cast<unsigned long>(bytes/1000000),static_cast<unsigned long>(bytes%1000000/100000)):
               bytes>=1000?text("%lu kB",static_cast<unsigned long>(bytes/1000)):text("%lu B",static_cast<unsigned long>(bytes));
    }
    const char* modifiedText(const Entry& e,bool detail) {
        std::tm date{};
        if(!e.modified)return "DATE UNKNOWN";
        const time_t shown=e.modified+clocks::minutesAhead(clocks::zone(zone_),e.modified)*60;
        if(!gmtime_r(&shown,&date))return "DATE UNKNOWN";
        if(detail)return text("%04d-%02d-%02d %02d:%02d",date.tm_year+1900,date.tm_mon+1,date.tm_mday,date.tm_hour,date.tm_min);
        static constexpr const char* months[]={"JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC"};
        return text("%02d %s %02d:%02d",date.tm_mday,months[date.tm_mon],date.tm_hour,date.tm_min);
    }
    // "21:57" UTC, of the drive that is open, as the holder's clocks had it. The file gives no day with
    // it: a time before the drive's start is of the day after. Undated, it stays UTC and says so.
    const char* heardText(const char* first) {
        clocks::Civil at{};unsigned hour=0,minute=0;
        if(!clocks::parse(facts_.summary.started,at) || std::sscanf(first,"%2u:%2u",&hour,&minute)!=2)return text("%s UTC",first);
        const int64_t start=clocks::seconds(at);
        at.hour=static_cast<int>(hour);at.minute=static_cast<int>(minute);
        int64_t then=clocks::seconds(at);if(then<start)then+=86400;
        const auto shown=clocks::local(zone_,then);
        return text("%02d:%02d%s",shown.hour,shown.minute,clocks::suffix(zone_));
    }
    const char* rowName(const char* name) {
        for(const auto& type:types_) {
            const auto n=std::strlen(type.prefix);
            if(std::strncmp(name,type.prefix,n))continue;
            const auto digits=std::strspn(name+n,"0123456789");
            if(digits && name[n+digits]=='.')return text("%s %.*s",type.title,int(digits),name+n);
        }
        return name;
    }
    // A recording, by its name: the only kind of file the services take.
    static bool sendableName(const char* name) {
        const std::size_t n=std::strlen(name);
        return !std::strncmp(name,"lookout_wardrive_",17) && n>21 && !std::strcmp(name+n-4,".csv");
    }
    bool sendable(const Entry& e) const {return sendableName(e.name) || (folders::folderId(query_.folder)>=0 && !std::strcmp(e.name,"Sightings.csv"));}
    void requestUpload(const char* name) {
        std::snprintf(uploadFile_,sizeof uploadFile_,"%s",name);++uploadAsked_;uploads_.state=Uploads::Starting;
        if(uploads_.stays)keysSaved_=false;     // No restart forgets it there: what this run comes to is news again.
        uploadFromDrive_=false;sendPicked_=false;
        current_=Upload;scroll()=0;
    }
    void sendDrive(int number) {char name[32];std::snprintf(name,sizeof name,"lookout_wardrive_%03d.csv",folders::firstFolderId+number);requestUpload(name);}
    // The folder that holds the drives: where several can be ticked and sent together.
    bool atDrives() const {return folderMode_ && !std::strcmp(query_.folder,folders::drives);}
    static int driveOf(const Entry& e) {
        char path[80];
        const int id=e.directory && folders::join(path,sizeof path,folders::drives,e.name)?folders::folderId(path):-1;
        return id<folders::firstFolderId?-1:id-folders::firstFolderId;
    }
    std::size_t pickedAt(int number) const {std::size_t i=0;while(i<pickedCount_ && picked_[i]!=number)++i;return i;}
    static const char* kindOf(const char* name) {
        return !std::strcmp(name,"Summary.csv")?"SUMMARY":(!std::strcmp(name,"Sightings.csv") || std::strstr(name,"wardrive"))?"WARDRIVE":(!std::strcmp(name,"Track.gpx") || std::strstr(name,"lookout_track_"))?"TRACK":std::strstr(name,"matches")?"ALERT LOG":std::strstr(name,"journal")?"JOURNAL":std::strstr(name,"lookout_coverage_")?"COVERAGE":std::strstr(name,"lookout_nodes_")?"NODES":std::strstr(name,"lookout_clients_")?"CLIENTS":std::strstr(name,"lookout_channels_")?"CHANNELS":"OTHER";
    }
    void build() override {
        switch(current_) {
        case Files: {
            title(query_.focused()?"SAVED DRIVE":query_.folder[0]?std::strrchr(query_.folder,'/')+1:query_.drives?"DRIVES":"FILES");
            tabs({folderMode_?"FOLDERS":"ALL","DRIVES","UPLOAD"},query_.drives?1:0);
            const bool older=listed_ && count_ && total_>count_;
            const bool newest=query_.after.name[0];
            // Before the list is measured: the last row must scroll clear of the bar.
            if(!query_.drives && (!folderMode_ || !query_.folder[0] || !std::strcmp(query_.folder,"/")) && card_ && listed_ && !purging_)primary("DELETE OLD LOGS",R::Warning,skateboard::Glyph::None);
            if(atDrives() && card_ && listed_ && count_ && !uploads_.busy())primary("SELECT",R::AccentHigh,skateboard::Glyph::None);
            if(listed_ && readError_)primary("RETRY",R::Warning,skateboard::Glyph::None);
            if(purging_)status("DELETING OLD LOGS",R::Warning,skateboard::Glyph::None);
            else if(purgedTold_)status(text("DELETED %u OLD LOGS",purgedCount_),R::Success,skateboard::Glyph::None);
            else if(!listed_)status("READING THE CARD",R::Muted,skateboard::Glyph::None);
            else if(readError_)status("CARD READ FAILED",R::Warning,skateboard::Glyph::None);
            else if(!card_)status("NO CARD",R::Danger,skateboard::Glyph::None);
            else if(query_.focused() && count_<unsigned(bool(query_.csv[0]))+unsigned(bool(query_.track[0])))status("FILE MISSING",R::Warning,skateboard::Glyph::None);
            else if(total_>count_)status(text("%u OF %u, %lu kB",static_cast<unsigned>(count_),static_cast<unsigned>(total_),static_cast<unsigned long>(totalKilobytes_)),R::Muted,skateboard::Glyph::None);
            else if(atDrives())status(text("%u DRIVES",static_cast<unsigned>(total_)),R::Muted,skateboard::Glyph::None);
            else status(text("%u FILES, %lu kB",static_cast<unsigned>(total_),static_cast<unsigned long>(totalKilobytes_)),R::Muted,skateboard::Glyph::None);
            const auto window=windowedList(count_+older+newest,skateboard::denseListRows);
            for(std::size_t i=window.first;i<window.first+window.count;++i) {
                if(i>=count_) {
                    const bool next=older && i==count_;
                    auto& r=row(next?"OLDER FILES":"BACK TO NEWEST");r.action=next?Older:Newest;r.id=most+(next?1:2);
                    continue;
                }
                const Entry& e=entries_[i];
                auto& r=row(rowName(e.name));r.id=i+1;r.action=RowBase+i;
                r.subtitle=e.directory?atDrives() && driveOf(e)>=0?modifiedText(e,false):"FOLDER":text("%s  %s",modifiedText(e,false),sizeText(e.bytes));r.smallerSecondary=true;
                r.valueRole=R::Muted;if(entries_[i].open)r.mark=R::Danger;      // A mark on a file being written now.
            }
            break;
        }
        case File: {
            const Entry& e=entries_[selected_];
            title("FILE");
            field("NAME",e.name);field("MODIFIED",modifiedText(e,true));field("SIZE",text("%lu BYTES",static_cast<unsigned long>(e.bytes)));field("KIND",kindOf(e.name));
            field("STATE",e.open?"BEING WRITTEN":"CLOSED",e.open);
            if(!e.open)detailButtons("DELETE",sendable(e) && !uploads_.busy()?"SEND":nullptr);   // Not while it is being written.
            break;
        }
        case Drive: buildDrive();break;
        case SendDrive: title(text("DRIVE %03d",drive_));ask(text("SEND DRIVE %03d?",drive_),sendCost(),"SEND");break;
        case SendPicked: title("SEND DRIVES");ask(text("SEND %u DRIVE%s?",static_cast<unsigned>(pickedCount_),pickedCount_==1?"":"S"),sendCost(),"SEND");break;
        case Pick: {
            title("SELECT");
            const bool older=listed_ && count_ && total_>count_,newest=query_.after.name[0];
            // Before the list is measured: the last row must scroll clear of the bar.
            if(pickedCount_)primary("SEND",R::AccentHigh,skateboard::Glyph::None);
            if(!listed_)status("READING THE CARD",R::Muted,skateboard::Glyph::None);
            else if(readError_)status("CARD READ FAILED",R::Warning,skateboard::Glyph::None);
            else if(!card_)status("NO CARD",R::Danger,skateboard::Glyph::None);
            else if(pickedCount_==mostPicked)status(text("%u AT MOST",static_cast<unsigned>(mostPicked)),R::Warning,skateboard::Glyph::None);
            else if(pickedCount_)status(text("%u TICKED",static_cast<unsigned>(pickedCount_)),R::AccentHigh,skateboard::Glyph::None);
            else status("TICK DRIVES TO SEND",R::Muted,skateboard::Glyph::None);
            const auto window=windowedList(count_+older+newest,skateboard::denseListRows);
            for(std::size_t i=window.first;i<window.first+window.count;++i) {
                if(i>=count_) {
                    const bool next=older && i==count_;
                    auto& r=row(next?"OLDER DRIVES":"BACK TO NEWEST");r.action=next?Older:Newest;r.id=most+(next?1:2);
                    continue;
                }
                const Entry& e=entries_[i];const int number=driveOf(e);
                const bool on=number>=0 && pickedAt(number)<pickedCount_;
                auto& r=row(e.name,number<0?"":on?"[X]":"[ ]");r.id=i+1;r.action=RowBase+i;
                r.subtitle=number<0?"NOT A DRIVE":modifiedText(e,false);r.smallerSecondary=true;
                r.valueRole=on?R::AccentHigh:R::Muted;if(on)r.mark=R::AccentHigh;
            }
            break;
        }
        case Track: case Marks: case Mark: buildTrack();break;
        case Remove: title("FILE");ask("DELETE FILE?",entries_[selected_].name,"DELETE");break;
        case Purge: title("FILES");ask("DELETE OLD LOGS?","RECORDINGS ARE KEPT","DELETE");break;
        case Upload: {
            using U=Uploads;
            // The small second lines are longer than text() holds.
            auto small=[&,n=std::size_t{0}](const char* format,auto... v) mutable {
                auto& out=uploadLines_[n++%uploadLines_.size()];std::snprintf(out.data(),out.size(),format,v...);return static_cast<const char*>(out.data());
            };
            title("UPLOAD");rowLines(skateboard::denseListRows);
            if(!alone_)tabs({folderMode_?"FOLDERS":"ALL","DRIVES","UPLOAD"},2);
            // A service a row: how it stands, and in small why. Between runs a tap goes to the keys.
            for(std::size_t i=0;i<U::services;++i) {
                const auto& sv=uploads_.service[i];
                const char* value="...";const char* line="";R role=R::Muted;
                if(uploads_.state==U::Sending && uploads_.to==i) {
                    role=R::Bright;
                    if(uploads_.phase==U::Waiting){value="WAITING";line="SENT, WAITING FOR ITS ANSWER";}
                    else {value=text("%u%%",uploads_.percent);line=uploads_.phase==U::Packing?"PACKING":"SENDING";}
                } else if(uploads_.state==U::Sending) {
                    // During a run the others say what they have had of it. What is due on the whole card waits till it is over.
                    value=!sv.key?"NO KEY":sv.stopped?"STOPPED":text("%u SENT",sv.ran);line="IN THIS RUN";
                    if(sv.key && sv.stopped)role=R::Warning;
                } else if(uploads_.state!=U::Unknown) {
                                        if(!sv.described){value="NOT BUILT";line="LOOKOUT CANNOT SEND THERE YET";}
                    else if(!sv.key){value="NO KEY";line="TAP TO ADD IT";role=R::Warning;}
                    else {
                        // One SEND ALL leaves out has nothing due: SEND on a named drive reaches it.
                        if(!sv.sendAll)line=sv.refused?small("NOT IN SEND ALL, %u REFUSED",sv.refused):small("NOT IN SEND ALL, %u LEFT",sv.due);
                        else if(sv.refused)line=small("%u DUE, %u SENT, %u REFUSED",sv.due,sv.sent,sv.refused);
                        else line=small("%u DUE, %u SENT",sv.due,sv.sent);
                        if(sv.stopped){value="STOPPED";role=R::Warning;}
                        else if(!sv.sendAll){value=text("%u SENT",sv.sent);role=R::Text;}
                        else if(sv.due){value=text("%u DUE",sv.due);role=R::Warning;}
                        else if(sv.refused){value=text("%u REFUSED",sv.refused);role=R::Warning;}
                        else if(sv.sent){value="UP TO DATE";role=R::Success;}
                        else value="NO DRIVES";
                    }
                }
                auto& r=row(U::names[i],value);r.subtitle=line;r.smallerSecondary=true;r.valueRole=role;
                if(!uploads_.busy())r.action=OpenKeys+(sv.key || uploads_.state==U::Unknown?U::services:i);
            }
            {
                const bool counted=uploads_.state==U::Idle;
                const bool missing=counted && !uploads_.network,failed=counted && uploads_.ended==U::NotJoined;
                auto& r=row("WI-FI + KEYS",uploads_.busy()?"":missing?"SET UP":failed?"CHECK IT":"CHANGE");
                r.subtitle=missing?"NO NETWORK CHOSEN YET":failed?"THE NETWORK WAS NOT JOINED":"YOUR NETWORK, YOUR ACCOUNTS";
                r.smallerSecondary=true;r.valueRole=missing || failed?R::Warning:R::Text;
                if(!uploads_.busy())r.action=OpenKeys+U::services;
            }
            // Beside the button there is room for fifteen letters at full size.
            static constexpr const char* ends[]={"NOT SENT YET","","NO KEYS YET","NO NETWORK","NOT JOINED","STOP REC FIRST","NO CARD","NO MEMORY","CHECK FILES","RADIO IS BUSY"};
            auto say=[&](const char* words,R role){status(words,role,skateboard::Glyph::None);};
            switch(uploads_.state) {
            case U::Unknown: say("READING CARD",R::Muted);break;
            case U::Starting: say("READING CARD",R::Warning);break;
            case U::Joining: say("JOINING WI-FI",R::Warning);break;
            case U::Sending: say(text("%u OF %u",uploads_.job,uploads_.jobs),R::Warning);break;
            case U::Resting: say("BACK WITH NODES",R::Warning);break;
            case U::Finishing: say(uploads_.stays?"LEAVING WI-FI":"RESTARTING",R::Warning);break;
            default:
                if(uploads_.ended!=U::Never && uploads_.ended!=U::Done)say(ends[uploads_.ended],R::Danger);
                else if(!uploads_.network)say("NO NETWORK",R::Danger);
                else if(uploads_.ended==U::Done)say(uploads_.askedNow?text("%u OF %u SENT",uploads_.sentNow,uploads_.askedNow):"NOTHING TO SEND",uploads_.sentNow<uploads_.askedNow?R::Warning:R::Success);
                else say(ends[U::Never],R::Muted);
            }
            if(canSendAll())primary("SEND ALL",R::AccentHigh,skateboard::Glyph::None);
            else if(canCancel())primary("CANCEL",R::Bright,skateboard::Glyph::None);
            break;
        }
        case Send: title("UPLOAD");ask(text("SEND %u RECORDINGS?",uploads_.recordings()),sendCost(),"SEND");break;
        case SendOne: title("FILE");ask(text("SEND %s?",rowName(entries_[selected_].name)),sendCost(),"SEND");break;
        }
    }
    bool on(skateboard::Action action) override {
        switch(current_) {
        case Files:
            if(action==Navigate && folderMode_){
                if(fromDrive_ && folders::folderId(query_.folder)==folders::firstFolderId+drive_)openDrive(drive_);   // Back to the drive's page.
                else if(!query_.folder[0] || !std::strcmp(query_.folder,"/"))open(query_.drives);
                else {char* slash=std::strrchr(query_.folder,'/');if(slash==query_.folder)open();else {*slash=0;refreshFolder();}}
            } else if(action==TabBase || action==TabBase+1)open(action==TabBase+1);
            else if(action==TabBase+2){current_=Upload;scroll()=0;recount();}
            else if(action==Older && count_ && total_>count_) {
                query_.after=entries_[count_-1];clearListing();++asked_;
            } else if(action==Newest && query_.after.name[0]){query_.after={};clearListing();++asked_;}
            else if(action==Primary && listed_ && readError_){clearListing();++asked_;}
            else if(action==Primary && atDrives() && card_ && listed_ && count_ && !uploads_.busy()){pickedCount_=0;sendPicked_=false;current_=Pick;scroll()=0;}
            else if(action==Primary && !query_.drives && (!folderMode_ || !query_.folder[0] || !std::strcmp(query_.folder,"/")) && card_ && listed_ && !purging_)current_=Purge;
            else if(action>=RowBase && action<RowBase+count_){purgedTold_=false;selected_=action-RowBase;
                if(entries_[selected_].directory){
                    char path[sizeof query_.folder];const char* name=entries_[selected_].name;
                    if(!std::strcmp(query_.folder,folders::drives) && !std::strcmp(name,"Earlier drives")){query_.drives=true;query_.folder[0]=0;}
                    else if(!std::strcmp(query_.folder,folders::home) && !std::strcmp(name,"SD root")){query_.drives=false;query_.folder[0]=0;}
                    else if(folders::join(path,sizeof path,query_.folder,name))std::strcpy(query_.folder,path);
                    else break;
                    if(const int id=folders::folderId(query_.folder);id>=0){openDrive(id-folders::firstFolderId);break;}
                    refreshFolder();break;
                }
                std::snprintf(shown_,sizeof shown_,"%s",entries_[selected_].name);current_=File;}
            break;
        case Drive:
            if(action==Navigate){std::strcpy(query_.folder,folders::drives);refreshFolder();current_=Files;}
            else if(action==Primary){fromDrive_=true;refreshFolder();current_=Files;}
            else if(action==ButtonA && driveSendable())current_=SendDrive;
            else if(action==ButtonB && trackOffered()) {
                // Being read, or read through: the way is in hand. With only the drive's own small file read, ask for the rest.
                if(facts_.state!=DriveFacts::Reading && !facts_.whole){trackWanted_=true;facts_.state=DriveFacts::Waiting;++driveAsked_;}
                current_=Track;
            }
            break;
        case Track:
            if(action==Navigate)current_=Drive;
            else if(action==Primary && markCount_){current_=Marks;scroll()=0;}
            else if(action==TrackPage::Closer)track_.pressed();
            else if(action==TrackPage::Move)track_.move(touched_);
            else if(action>=TrackPage::MarkBase && action<TrackPage::MarkBase+markCount_)openMark(action-TrackPage::MarkBase,Track);
            break;
        case Marks:
            if(action==Navigate)current_=Track;
            else if(action>=RowBase && action<RowBase+markCount_)openMark(action-RowBase,Marks);
            break;
        case Mark:
            if(action==Navigate)current_=markFrom_;
            break;
        case File:
            if(action==Navigate)current_=Files;
            else if(action==ButtonA && !entries_[selected_].open)current_=Remove;
            else if(action==ButtonB && !entries_[selected_].open && sendable(entries_[selected_]) && !uploads_.busy())current_=SendOne;
            break;
        case SendDrive:
            if(action==Yes)sendDrive(drive_);
            else if(action==No || action==Navigate)current_=Drive;
            break;
        case Pick:
            if(action==Navigate)current_=Files;
            else if(action==Older && count_ && total_>count_){query_.after=entries_[count_-1];clearListing();++asked_;}
            else if(action==Newest && query_.after.name[0]){query_.after={};clearListing();++asked_;}
            else if(action==Primary && pickedCount_)current_=SendPicked;
            else if(action>=RowBase && action<RowBase+count_) {
                const int number=driveOf(entries_[action-RowBase]);
                if(number<0)break;
                const std::size_t at=pickedAt(number);
                if(at<pickedCount_){for(std::size_t i=at+1;i<pickedCount_;++i)picked_[i-1]=picked_[i];--pickedCount_;}
                else if(pickedCount_<mostPicked)picked_[pickedCount_++]=static_cast<uint16_t>(number);
            }
            break;
        case SendPicked:
            if(action==Yes && pickedCount_==1)sendDrive(picked_[0]);
            else if(action==Yes){requestUpload("");sendPicked_=true;}
            else if(action==No || action==Navigate)current_=Pick;
            break;
        case Remove:
            if(action==Yes){dueChanged();if(query_.folder[0])folders::join(deleting_,sizeof deleting_,query_.folder,entries_[selected_].name);else std::snprintf(deleting_,sizeof deleting_,"%s",entries_[selected_].name);current_=Files;scroll()=0;}
            else if(action==No || action==Navigate)current_=File;
            break;
        case Upload:
            if(uploads_.stays && uploads_.busy() && (action==TabBase || action==TabBase+1 || action==Navigate))break;   // Held: its other pages would show a board with no nodes.
            if(action==TabBase || action==TabBase+1 || action==Navigate)open(action==TabBase+1);
            else if(action==Primary && canSendAll())current_=Send;
            else if(action==Primary && canCancel())++cancelAsked_;
            break;
        case Send:
            if(action==Yes)requestUpload("");
            else if(action==No || action==Navigate)current_=Upload;
            break;
        case SendOne:
            if(action==Yes){
                int id=folders::folderId(query_.folder);
                if(id>=0){char name[32];std::snprintf(name,sizeof name,"lookout_wardrive_%03d.csv",id);requestUpload(name);}
                else requestUpload(entries_[selected_].name);
            }
            else if(action==No || action==Navigate)current_=File;
            break;
        case Purge:
            if(action==Yes){purging_=true;purgedTold_=false;current_=Files;scroll()=0;}
            else if(action==No || action==Navigate)current_=Files;
            break;
        }
        return false;
    }

private:
    bool folderMode_=false;
    // A drive's folder opens on what the drive came to; its files are one button further.
    void openDrive(int number) {current_=Drive;scroll()=0;fromDrive_=false;drive_=number;facts_={};trackWanted_=false;track_.whole();++driveAsked_;}
    bool onDrive() const {return current_==Drive || current_==SendDrive || current_==Track || current_==Marks || current_==Mark;}
    bool trackOffered() const {return facts_.state==DriveFacts::Waiting || facts_.state==DriveFacts::Reading || facts_.state==DriveFacts::Ready || facts_.state==DriveFacts::NoMemory;}   // The last: asked again.
    // Its sightings are closed and there is something in them, as far as is known.
    bool driveSendable() const {return trackOffered() && !uploads_.busy() && (facts_.state!=DriveFacts::Ready || facts_.summary.networks || facts_.summary.devices);}
    void openMark(std::size_t which,Page from) {mark_=which;markFrom_=from;current_=Mark;scroll()=0;}
    // 1,234,567, so a count of thousands is read at a glance.
    const char* grouped(uint32_t n,const char* after="") {
        const unsigned long a=n/1000000,b=n/1000%1000,c=n%1000;
        return a?text("%lu,%03lu,%03lu%s",a,b,c,after):b?text("%lu,%03lu%s",b,c,after):text("%lu%s",c,after);
    }
    void buildDrive() {
        using D=DriveFacts;
        const auto& s=facts_.summary;const bool known=facts_.state==D::Ready || s.recorded;   // The drive's own file is whole; its TRACK may still be being read.
        auto some=[&](uint32_t n) {return known || (n && facts_.state==D::Reading);};   // While it is read, only what has been met.
        title(text("DRIVE %03d",drive_));
        const char* undated=known?"NOT KNOWN":"-";
        clocks::Civil at{};const bool dated=clocks::parse(s.started,at);
        if(dated)at=clocks::local(zone_,clocks::seconds(at));
        field("DATE",dated?text("%04d-%02d-%02d",at.year,at.month,at.day):undated);
        field("STARTED",dated?text("%02d:%02d%s",at.hour,at.minute,clocks::suffix(zone_)):undated);
        field("TIME",!some(s.seconds)?"-":s.seconds>=3600?text("%lu H %02lu MIN",static_cast<unsigned long>(s.seconds/3600),static_cast<unsigned long>(s.seconds/60%60)):
                     text("%lu MIN %02lu S",static_cast<unsigned long>(s.seconds/60),static_cast<unsigned long>(s.seconds%60)));
        {   // Feet and miles, as the Drive page has them.
            const uint64_t feet=(static_cast<uint64_t>(s.metres)*3281+500)/1000,hundredths=(feet*100+2640)/5280;
            field("DISTANCE",!some(s.metres)?"-":feet<1000?text("%lu ft",static_cast<unsigned long>(feet)):
                             text("%lu.%02lu mi",static_cast<unsigned long>(hundredths/100),static_cast<unsigned long>(hundredths%100)));
        }
        field("NETWORKS",some(s.networks)?grouped(s.networks,s.atLeast?" OR MORE":""):"-");
        field("BLUETOOTH",some(s.devices)?grouped(s.devices,s.atLeast?" OR MORE":""):"-");
        // Only the recording itself can say these: a drive without its own file does not know them.
        const char* unknown=known?"NOT RECORDED":"-";
        field("ALERTS",known && s.recorded?grouped(s.alerts):unknown,known && s.recorded && s.alerts);
        field("CARD",known && s.recorded?s.cardErrors?grouped(s.cardErrors,s.cardErrors==1?" ERROR":" ERRORS"):"NO ERRORS":unknown,known && s.recorded && s.cardErrors);
        field("ROWS LOST",known && s.recorded?s.rowsLost?grouped(s.rowsLost):"NONE":unknown,known && s.recorded && s.rowsLost);
        detailButtons(driveSendable()?"SEND":nullptr,trackOffered()?"TRACK":nullptr);
        primary("FILES",R::AccentHigh,skateboard::Glyph::None);
        driveStatus();
        if(facts_.state==D::Ready)status(s.recorded && (s.cardErrors || s.rowsLost)?s.rowsLost?"SAVED WITH GAPS":"SAVED, CARD RECOVERED":"SAVED",
                                         s.recorded && s.rowsLost?R::Warning:R::Success,skateboard::Glyph::None);
    }
    void driveStatus() {
        using D=DriveFacts;
        switch(facts_.state) {
        case D::Waiting: status("READING THE CARD",R::Muted,skateboard::Glyph::None);break;
        case D::Reading: status(text("READING THE DRIVE %u%%",unsigned(facts_.percent)),R::Warning,skateboard::Glyph::None);break;
        case D::Ready: break;
        case D::BeingRecorded: status("BEING RECORDED NOW",R::Warning,skateboard::Glyph::None);break;
        case D::NoFiles: status("NO RECORDING IN IT",R::Warning,skateboard::Glyph::None);break;
        case D::NoCard: status("NO CARD",R::Danger,skateboard::Glyph::None);break;
        case D::Failed: status("CARD READ FAILED",R::Danger,skateboard::Glyph::None);break;
        case D::NoMemory: status("NO MEMORY TO READ IT",R::Warning,skateboard::Glyph::None);break;
        }
    }
    // The marks shown: all but those of a family the settings have switched off.
    void gatherMarks() {
        markCount_=0;
        const auto* r=facts_.route;
        if(!r || !words_.list)return;
        for(std::size_t i=0;i<r->markCount;++i) {
            const auto w=r->marks[i].watch;
            if(words_.told && !words_.told(words_.who,w))continue;
            alerts_[markCount_]=words_.list->tier(w)==recon::watchAlert;marks_[markCount_++]=static_cast<uint8_t>(i);
        }
    }
    const drives::Route::Mark& markAt(std::size_t i) const {return facts_.route->marks[marks_[i]];}
    void buildTrack() {
        gatherMarks();
        if(current_==Mark && mark_>=markCount_)current_=Track;
        if(current_==Marks && !markCount_)current_=Track;
        if(current_==Track) {
            title(text("DRIVE %03d",drive_));
            driveStatus();
            if(facts_.state==DriveFacts::Ready)status(!markCount_?"NO ALERT MATCHES":text("%u%s ALERT MATCH%s",static_cast<unsigned>(markCount_),facts_.route->more?"+":"",markCount_==1 && !facts_.route->more?"":"ES"),
                                                      markCount_?R::Danger:R::Success,skateboard::Glyph::None);
            if(markCount_)primary("LIST",R::AccentHigh,skateboard::Glyph::None);
            track_.place(contentSize(),screen_.width?skateboard::sized(theme(),screen_):theme(),facts_.route,marks_.data(),alerts_.data(),markCount_,
                         facts_.state==DriveFacts::Waiting || facts_.state==DriveFacts::Reading?"READING":facts_.state==DriveFacts::NoMemory?"NOT READ":"NO TRACK IN IT");
            if(track_.closer())status("TAP MAP TO MOVE",R::Muted,skateboard::Glyph::None);   // In the foot, where it lies over nothing. How many matches there are is of the whole drive.
            return;
        }
        if(current_==Marks) {
            title("MATCHES");
            const auto window=windowedList(markCount_,skateboard::denseListRows);
            for(std::size_t i=window.first;i<window.first+window.count;++i) {
                const auto& m=markAt(i);
                auto& r=row(words_.list->label(m.watch),text("%d dBm",m.signal));
                r.id=i+1;r.action=RowBase+i;r.subtitle=text("%s  %s",heardText(m.first),m.bluetooth?"BLUETOOTH":"WIFI");r.smallerSecondary=true;
                r.valueRole=R::Muted;r.mark=alerts_[i]?R::Danger:R::Warning;
            }
            return;
        }
        const auto& m=markAt(mark_);
        title(text("%u OF %u",static_cast<unsigned>(mark_+1),static_cast<unsigned>(markCount_)));
        field("MATCH",words_.list->label(m.watch),true);
        if(words_.kinds && m.watch<=words_.kindCount)if(const char* kind=family::kindWord(words_.kinds[m.watch-1]);kind[0])field("MAKES",kind);
        field("HEARD BY",m.bluetooth?"BLUETOOTH":"WIFI");
        field("NAME",m.name[0]?m.name:"NONE GIVEN");
        field("FIRST HEARD",heardText(m.first));
        field("LOUDEST",text("%d dBm",m.signal));
        field("ROWS",grouped(m.rows));
        field("ADDRESS",text("%02X:%02X:%02X",m.address[0],m.address[1],m.address[2]));      // In halves: whole it would be drawn small.
        field("ENDING",text("%02X:%02X:%02X",m.address[3],m.address[4],m.address[5]));
    }
    const skateboard::Screen& custom() const override {return track_;}
    static constexpr int slidPixels=16;
    int drive_=-1;uint32_t driveAsked_=0;bool fromDrive_=false,trackWanted_=false;DriveFacts facts_{};
    uint8_t zone_=0;skateboard::Size screen_{};MarkWords words_{};TrackPage track_;skateboard::Point touched_{};bool early_=false;std::size_t markCount_=0,mark_=0;Page markFrom_=Track;
    std::array<uint8_t,drives::Route::mostMarks> marks_{};std::array<bool,drives::Route::mostMarks> alerts_{};
    void refreshFolder(){if(query_.folder[0])query_.drives=!std::strncmp(query_.folder,folders::drives,sizeof folders::drives-1);query_.after={};query_.csv[0]=query_.track[0]=0;clearListing();++asked_;}
    void clearListing() {listed_=false;count_=total_=0;scroll()=0;}
    Listing query_{};bool readError_=false;
    struct FileType {const char* prefix;const char* title;};
    static constexpr FileType types_[]={{"lookout_wardrive_","Wardrive"},{"lookout_track_","Track"},{"lookout_coverage_","Coverage"},{"lookout_nodes_","Nodes"},{"lookout_clients_","Clients and probes"},{"lookout_channels_","Nodes by channel"},
        {"lookout_journal_","Scan journal"},{"skateboard_matches_","Alert log"}};
    Page current_=Files;std::size_t selected_=0,count_=0,total_=0;
    uint32_t totalKilobytes_=0,asked_=0;bool card_=false,listed_=false,purging_=false,purgedTold_=false;unsigned purgedCount_=0;
    std::array<Entry,most> entries_{};
    char shown_[32]{},deleting_[112]{};
    Uploads uploads_{};uint32_t uploadAsked_=0,cancelAsked_=0,countAsked_=0;bool alone_=false,dueKnown_=false,keysSaved_=false;
    void forgive() {if(uploads_.ended==Uploads::NoKeysFile || uploads_.ended==Uploads::NoNetworkName || uploads_.ended==Uploads::NotJoined)uploads_.ended=Uploads::Never;}
    std::array<std::array<char,36>,3> uploadLines_{};
    bool canSendAll() const {return uploads_.state==Uploads::Idle && uploads_.network && uploads_.due();}
    bool canCancel() const {return uploads_.busy() && uploads_.state!=Uploads::Finishing;}
    // Under each question before a SEND: what the board gives up while it sends.
    const char* sendCost() const {return uploads_.stays?"NODE LINK PAUSES.":"RESTARTS. SCANS PAUSE.";}
    char uploadFile_[32]{};bool uploadFromDrive_=false,sendPicked_=false;
    std::array<uint16_t,mostPicked> picked_{};std::size_t pickedCount_=0;
};
}
