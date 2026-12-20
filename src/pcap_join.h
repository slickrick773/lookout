#pragma once
#include "pcap_record.h"
#include "storage_owner.h"

namespace lookout::pcap {
// The card's writer moves bytes, not records: when a file is lost it starts another and
// writes again from the last sync, wherever in a record that fell. A capture file that began
// part-way through a record would not read in Wireshark (the pull of 2026-12-06: the second
// file began with the last 22 bytes of a frame). So this follows the records as they pass and
// keeps the start of the one a sync falls inside; a new file is given that start first and so
// begins on a whole record. The file that was lost may end in a cut record, and what it kept
// after its last sync is in the next one too. Pure: bytes in, bytes out.
class Join {
public:
    static constexpr std::size_t most=recordHeaderBytes+radiotapBytes+snapDefault;   // The longest record this capture writes.
    // These bytes went to the file.
    void wrote(const uint8_t* bytes,std::size_t count) {
        while(count && !lost_) {
            const std::size_t whole=have_<recordHeaderBytes?recordHeaderBytes:recordHeaderBytes+length();
            const std::size_t take=count<whole-have_?count:whole-have_;
            std::memcpy(now_+have_,bytes,take);have_+=take;bytes+=take;count-=take;
            if(have_<recordHeaderBytes)break;                     // The rest of the header comes with the next bytes.
            if(recordHeaderBytes+length()>most){lost_=true;have_=0;}   // Not a record of ours: the place is lost, and nothing is put back.
            else if(have_==recordHeaderBytes+length())have_=0;    // A whole record has gone by.
        }
    }
    // The file was synced: what is in it now is what a new file would follow on from.
    void synced() {std::memcpy(mark_,now_,have_);marked_=have_;lostAtMark_=lost_;}
    // A new file, which is written again from the last sync: the start of the record that sync
    // fell inside, to go in first. Nothing when it fell between two records.
    const uint8_t* rewind(std::size_t& count) {
        std::memcpy(now_,mark_,marked_);have_=marked_;lost_=lostAtMark_;
        count=have_;return now_;
    }
    // A new capture: its first byte is the start of a record.
    void clear() {have_=marked_=0;lost_=lostAtMark_=false;}
    bool lost() const {return lost_;}
private:
    std::size_t length() const {return std::size_t(now_[8])|std::size_t(now_[9])<<8|std::size_t(now_[10])<<16|std::size_t(now_[11])<<24;}
    uint8_t now_[most]{},mark_[most]{};
    std::size_t have_=0,marked_=0;
    bool lost_=false,lostAtMark_=false;
};

// The capture's sink: the card's file underneath, with every file made to begin on a whole record.
class JoinedSink final : public LogSink {
public:
    explicit JoinedSink(LogSink& file) : file_(file) {}
    bool write(const uint8_t* bytes,std::size_t count) override {
        if(!file_.write(bytes,count))return false;
        join_.wrote(bytes,count);return true;
    }
    bool sync() override {
        if(!file_.sync())return false;
        join_.synced();return true;
    }
    bool restart() override {
        if(!file_.restart())return false;
        std::size_t count=0;const uint8_t* start=join_.rewind(count);
        if(!count)return true;
        if(!file_.write(start,count))return false;                // Refused: the owner asks for another file, which gets the same start.
        ++joins_;return true;
    }
    void clear() {join_.clear();}
    uint32_t joins() const {return joins_;}                       // Files that were given the start of a record.
private:
    LogSink& file_;Join join_;uint32_t joins_=0;
};
}
