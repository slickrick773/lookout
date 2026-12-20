#pragma once
#include "skateboard/core/sightings.h"
#include "skateboard/core/storage_owner.h"
#include "skateboard/fixtures/mock_tables.h"
#include <atomic>
#include <cstdio>
#include <cstring>
// A stand-in for a Wi-Fi scanner: it fills the networks table and publishes it.
// Nothing here listens to a radio. The first twelve rows are the mock networks
// in recon_data.h; the rest are made up by formula so the table can be grown
// to its full size. step() is the scanner's whole job and may be called from
// any one task: on the board it runs in a task of its own, at the desk the
// application calls it from its tick. Only one caller at a time may step it.
namespace skateboard::fixture {
using namespace skateboard::core;       // A fixture header: it speaks Core's names.
class MockScanner {
public:
    static constexpr uint32_t everyMs=250;       // step() does nothing more often than this.
    static constexpr std::size_t growBy=24;      // Networks "found" per step until the target is reached.
    MockScanner() {write(0);}                    // The table starts with the twelve mock networks in it.
    MockScanner(const MockScanner&)=delete;
    MockScanner& operator=(const MockScanner&)=delete;

    const NetworkStore& store() const {return store_;}
    // How many networks the scan ends up with. It only grows towards this; it never drops rows.
    void target(std::size_t rows) {target_.store(rows<networks.size()?networks.size():rows>networkCapacity?networkCapacity:rows,std::memory_order_relaxed);}
    std::size_t target() const {return target_.load(std::memory_order_relaxed);}
    // Once the table is at its target, find one more network every `passes` publishes, and
    // drop a row to make room for it (rowToDrop). Zero: the table stays as it is.
    void churnEvery(uint32_t passes) {churn_.store(passes,std::memory_order_relaxed);}
    // Rows the pages ask to keep. The pages pin and unpin; the scanner only looks.
    NetworkPins& pins() {return pins_;}
    uint32_t replaced() const {return replaced_.load(std::memory_order_relaxed);}
    // Log a line for every network as it is found, to `log`. Null: no logging.
    void logTo(StorageOwner* log) {log_.store(log,std::memory_order_release);}
    // One pass of the scanner. Publishes when the readings have moved on or networks were added.
    void step(uint32_t nowMs) {
        if(steps_ && nowMs-lastMs_<everyMs)return;
        lastMs_=nowMs;++steps_;
        const uint32_t beat=nowMs/2000;
        if(beat==beat_ && count_>=target() && !churn_.load(std::memory_order_relaxed))return;
        if(!write(beat))drops_.fetch_add(1,std::memory_order_relaxed);
    }
    // For whoever watches the scanner: tables published, and passes lost because no bank was free.
    uint32_t published() const {return published_.load(std::memory_order_relaxed);}
    uint32_t dropped() const {return drops_.load(std::memory_order_relaxed);}

    // The made-up network that is the `index`th to be found. Its id is its number in that
    // order, so no two ever share one.
    static NetworkRow made(std::size_t index) {
        NetworkRow r{};
        r.id=static_cast<uint32_t>(index+1);
        if(index<networks.size()) {
            const auto& n=networks[index];
            std::snprintf(r.name,sizeof r.name,"%s",n.name);std::memcpy(r.bssid,n.bssid,6);
            for(std::size_t v=0;v<vendors.size();++v)if(!std::strcmp(n.vendor,vendors[v]))r.vendor=static_cast<uint8_t>(v);
            for(std::size_t s=0;s<securities.size();++s)if(!std::strcmp(n.security,securities[s]))r.security=static_cast<uint8_t>(s);
            r.channel=n.channel;r.widthMhz=n.widthMhz;r.base=n.signal;r.firstMinutes=n.firstMinutes;r.timesSeen=n.timesSeen;
            return r;
        }
        const unsigned i=static_cast<unsigned>(index);
        if(i%9!=4)std::snprintf(r.name,sizeof r.name,"NET %03u",i+1);
        const uint8_t bssid[6]={0x02,0x00,0x5E,static_cast<uint8_t>(0x20+(i>>8)),static_cast<uint8_t>(i),static_cast<uint8_t>(i*37+11)};
        std::memcpy(r.bssid,bssid,6);
        r.vendor=static_cast<uint8_t>(i%vendors.size());
        r.security=static_cast<uint8_t>(i%7==0?0:i%3==0?2:1);
        const bool high=i%5>=3;
        r.channel=high?highChannels[i%highChannels.size()]:lowChannels[i%lowChannels.size()];
        r.widthMhz=static_cast<uint8_t>(high?(i%2?80:40):20);
        r.base=static_cast<int8_t>(-42-static_cast<int>(i*37%52));
        r.firstMinutes=static_cast<uint16_t>(1+i%40);r.timesSeen=static_cast<uint16_t>(1+i*13%90);
        return r;
    }

private:
    bool write(uint32_t beat) {
        const std::size_t aim=target();
        const std::size_t count=count_<networks.size()?networks.size():
                                count_+growBy<aim?count_+growBy:count_<aim?aim:count_;
        const uint32_t churn=churn_.load(std::memory_order_relaxed);
        const bool another=churn && count_>=aim && count==count_ && (passes_+1)%churn==0;
        std::size_t found=found_;bool swapped=false;
        const bool done=store_.update([&](NetworkTable& t) {
            ++t.revision;
            for(std::size_t i=t.count;i<count;++i){t.rows[i]=made(found++);note(t.rows[i]);}
            t.count=count;
            // Every row is rewritten, as a scan pass would: the readings wander and the
            // revision is stamped on each, so a reader can tell a whole table from a torn one.
            auto read=[&](std::size_t i) {
                auto& r=t.rows[i];
                r.signal=static_cast<int8_t>(signalNow(r.base,beat,i));
                r.lastSeconds=static_cast<uint16_t>(secondsSince(r.base,beat,i));
                r.check=static_cast<uint16_t>(t.revision);
            };
            for(std::size_t i=0;i<count;++i)read(i);
            if(another) {
                // The table is full and one more turned up: a row makes way, and the newcomer
                // takes its place under an id of its own.
                const std::size_t out=rowToDrop(t,pins_);
                if(out<t.count){t.rows[out]=made(found++);read(out);note(t.rows[out]);swapped=true;}
            }
        });
        if(!done)return false;
        count_=count;found_=found;beat_=beat;++passes_;published_.fetch_add(1,std::memory_order_relaxed);
        if(swapped)replaced_.fetch_add(1,std::memory_order_relaxed);
        return true;
    }
    NetworkStore store_;
    // One line of text per network found: id, name, address, channel, level.
    void note(const NetworkRow& r) {
        StorageOwner* const log=log_.load(std::memory_order_acquire);if(!log)return;
        char line[64];
        const int length=std::snprintf(line,sizeof line,"%lu,%s,%02X:%02X:%02X:%02X:%02X:%02X,%u,%d\n",static_cast<unsigned long>(r.id),r.name,
                                       r.bssid[0],r.bssid[1],r.bssid[2],r.bssid[3],r.bssid[4],r.bssid[5],r.channel,r.base);
        if(length>0)log->append(line,static_cast<std::size_t>(length));
    }
    NetworkPins pins_;std::atomic<StorageOwner*> log_{nullptr};
    std::atomic<std::size_t> target_{networks.size()};std::size_t count_=0,found_=0;
    uint32_t lastMs_=0,beat_=0,steps_=0,passes_=0;
    std::atomic<uint32_t> published_{0},drops_{0},churn_{0},replaced_{0};
};
}
