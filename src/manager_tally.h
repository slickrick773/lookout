#pragma once
// What a manager's drive came to: the handheld's own small file (src/drive_summary.h, Summary.csv), filled
// from what this board itself wrote, so the saved drive's page and anything that reads the handheld's file
// reads this one. Each figure, and where it is from:
//   started_utc        the followed handheld's clock at the first place it said after the file was opened;
//   seconds            from the file's opening to the handheld's last word that it was recording, by this
//                      board's clock. A drive ended by the handheld going silent is not made longer by the wait;
//   metres             the track's own sum (manager_track.h): between the places heard, straight across;
//   wifi_networks,     the different addresses that got a row in the drive's file, told apart as the
//   bluetooth_devices  handheld tells them (Distinct), from the rows as they were written;
//   at_least           more were met than could be told apart;
//   alerts             the different addresses the match log was given as a warning or an alert in that time;
//   card_errors        writes the card refused, of the drive's two files;
//   card_restarts      always nought: this board does not start its card again;
//   rows_lost          rows and points the card's task could not keep, and frames from nodes there was no
//                      room to queue. A frame holds one row or several, so with a frame lost this is a floor.
// A POI's row is no alert, and neither is a row marked only.
// Pure: no card, no clock. One caller. Counts, a time and a distance only.
#include "drive_summary.h"
#include "skateboard/core/wigle.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout::manager {
class Tally {
public:
    // What stands outside this and is counted since the board started; the drive's share is what was added.
    struct Outside {uint32_t cardErrors=0,rowsLost=0;};
    Tally(drives::Distinct* things,drives::Distinct* told) : things_(things),told_(told) {}
    // Without the memory to tell things apart there is no such file, and the page reads the drive through.
    bool ready() const {return things_ && told_ && things_->ready() && told_->ready();}
    bool open() const {return open_;}
    void began(uint32_t nowMs,const Outside& now) {
        if(!ready())return;
        things_->clear();told_->clear();
        open_=true;beganMs_=lastMs_=nowMs;before_=now;started_[0]=0;networks_=devices_=0;
    }
    // The followed handheld has said again that it is recording.
    void word(uint32_t nowMs) {if(open_)lastMs_=nowMs;}
    // The handheld's time, whenever it is known: the first is the drive's start.
    void dated(const skateboard::core::wigle::Stamp& at) {
        if(!open_ || started_[0])return;
        std::snprintf(started_,sizeof started_,"%04u-%02u-%02u %02u:%02u",unsigned(at.year)%10000,unsigned(at.month)%100,unsigned(at.day)%100,unsigned(at.hour)%100,unsigned(at.minute)%100);
    }
    // What the record kept, as it was written: a row is counted under its address and its radio. The file's
    // two opening lines, and anything else that is not a row, are passed over.
    void kept(const char* text,std::size_t length) {
        uint8_t address[6];
        if(!open_ || !this->address(text,length,address))return;
        const bool wifi=ends(text,length,",WIFI\n"),bluetooth=!wifi && (ends(text,length,",BLE\n") || ends(text,length,",BT\n"));
        if(!wifi && !bluetooth)return;
        if(things_->add(address,bluetooth))++(bluetooth?devices_:networks_);
    }
    // A line of the match log, as it was written (manager_matches.h, air_alerts.h): counted when its tier is
    // one the owner is told of.
    void matched(const char* text,std::size_t length) {
        uint8_t address[6];bool bluetooth=false;char list[listRoom];
        if(open_ && told(text,length,address,bluetooth,list))told_->add(address,bluetooth);
    }
    // What such a line told: false for one marked only, a POI's, or no row. Its columns: ms, radio, list, tier,
    // address. `list` is what it matched, cut to its room.
    static constexpr std::size_t listRoom=24;
    static bool told(const char* text,std::size_t length,uint8_t (&address)[6],bool& bluetooth,char (&list)[listRoom]) {
        const char* field[5];std::size_t found=1;field[0]=text;
        for(std::size_t i=0;i<length && found<5;++i)if(text[i]==',')field[found++]=text+i+1;
        if(found<5)return false;
        const std::size_t tier=static_cast<std::size_t>(field[4]-field[3]-1),left=length-static_cast<std::size_t>(field[4]-text);
        const auto is=[&](const char* word) {return std::strlen(word)==tier && !std::memcmp(field[3],word,tier);};
        if(is("CORROBORATE") || is("POI") || !tier || !Tally::address(field[4],left,address))return false;
        const std::size_t word=std::min(listRoom-1,static_cast<std::size_t>(field[3]-field[2]-1));
        std::memcpy(list,field[2],word);list[word]=0;
        bluetooth=field[1][0]=='B';
        return true;
    }
    // The drive is over. `metres` is the track's; `now` as at began().
    drives::Summary ended(uint32_t metres,const Outside& now) {
        drives::Summary s;
        std::memcpy(s.started,started_,sizeof s.started);
        s.seconds=(lastMs_-beganMs_)/1000;s.metres=metres;s.networks=networks_;s.devices=devices_;
        s.atLeast=things_->full() || told_->full();
        s.alerts=static_cast<uint32_t>(told_->count());
        s.cardErrors=now.cardErrors-before_.cardErrors;s.cardRestarts=0;s.rowsLost=now.rowsLost-before_.rowsLost;
        s.recorded=true;open_=false;
        return s;
    }
    uint32_t networks() const {return networks_;}
    uint32_t devices() const {return devices_;}
private:
    static int hex(char c) {return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:c>='A' && c<='F'?c-'A'+10:-1;}
    // "02:00:5E:00:00:01," at the start of `text`.
    static bool address(const char* text,std::size_t length,uint8_t out[6]) {
        if(length<18 || text[17]!=',')return false;
        for(int i=0;i<6;++i) {
            const int high=hex(text[i*3]),low=hex(text[i*3+1]);
            if(high<0 || low<0 || (i<5 && text[i*3+2]!=':'))return false;
            out[i]=static_cast<uint8_t>(high*16+low);
        }
        return true;
    }
    static bool ends(const char* text,std::size_t length,const char* with) {
        const std::size_t n=std::strlen(with);
        return length>=n && !std::memcmp(text+length-n,with,n);
    }
    drives::Distinct* things_;drives::Distinct* told_;
    bool open_=false;uint32_t beganMs_=0,lastMs_=0,networks_=0,devices_=0;Outside before_{};char started_[17]{};
};
}
