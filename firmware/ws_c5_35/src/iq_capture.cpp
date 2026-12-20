#include "iq_capture.h"
#include <Arduino.h>
#include <algorithm>
#include <soc/soc.h>

// Espressif's radio library, undocumented: the first two are in its test part (radio/librftest.a).
extern "C" {
void adctrig(unsigned last,unsigned source,unsigned trigger,unsigned clock,unsigned,unsigned,unsigned,unsigned,unsigned);
void force_rx_gain(unsigned on,unsigned step,unsigned table);
void phy_set_chanfreq(unsigned mhz,unsigned wide);
void phy_stop_tx_tone(unsigned);
void phy_pbus_workmode(void);
void phy_pbus_xpd_tx_off(void);
void phy_pbus_xpd_rx_on(unsigned);
void phy_set_rxclk_en(unsigned);
unsigned phy_chip_i2c_readReg(unsigned block,unsigned host,unsigned at);
void phy_i2c_writeReg(unsigned block,unsigned host,unsigned at,unsigned value);
// The test part links a command line it is never given here.
int cmd_parse(char*,char*,int*,char**) {return -1;}
// Where the radio writes, at 0x40830000: named by spectrum_radio.py, kept out of the heap by spectrum_live.h.
extern volatile uint32_t lookout_iq_bank[];
}

namespace iq {
namespace {
constexpr uint32_t bankOwner=0x60095004;        // Who holds the memory block: the radio takes it, we take it back.
constexpr uint32_t gainState=0x600a702c;        // Bits 8 to 14: the gain table's last step.
constexpr unsigned clock20MHz=4,filterBlock=0x67,filterHost=1,filterAt=6,filter20MHz=12;
constexpr uint32_t untouched=0xF5A3C196u;       // Written before, to see what the radio wrote over. Its top bits may be anything.
}

unsigned gainMost() {
    const unsigned last=(REG_READ(gainState)>>8)&127u;
    return last<90?last:0;
}
void tune(unsigned mhz,unsigned gain) {
    force_rx_gain(0,0,0);                       // Let go of the old step: the library loads a table per frequency.
    phy_set_chanfreq(mhz,0);
    phy_stop_tx_tone(1);phy_pbus_workmode();phy_pbus_xpd_tx_off();
    phy_pbus_xpd_rx_on(1);phy_set_rxclk_en(1);
    delayMicroseconds(2);
    const unsigned most=gainMost();
    force_rx_gain(1,gain<most?gain:most,0);
}
bool take(std::size_t count) {
    for(std::size_t i=0;i<count;++i)lookout_iq_bank[i]=untouched;
    unsigned kept[2];
    for(unsigned i=0;i<2;++i) {
        kept[i]=phy_chip_i2c_readReg(filterBlock,filterHost,filterAt+i);
        phy_i2c_writeReg(filterBlock,filterHost,filterAt+i,(kept[i]&~63u)|filter20MHz);
    }
    const uint32_t owner=REG_READ(bankOwner);
    adctrig(count-1,0,0,clock20MHz,0,0,0,0,0);
    REG_WRITE(bankOwner,owner);
    for(unsigned i=0;i<2;++i)phy_i2c_writeReg(filterBlock,filterHost,filterAt+i,kept[i]);
    for(std::size_t i=0;i<count;++i)if(lookout_iq_bank[i]==untouched)return false;
    return true;
}
void keep(uint32_t* to,std::size_t count) {
    for(std::size_t i=0;i<count;++i)to[i]=lookout_iq_bank[i];
}
void release() {force_rx_gain(0,0,0);}
}
