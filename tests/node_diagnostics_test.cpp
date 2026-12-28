// The NODES page's reading of a node: asked against applied, freshness, queue and delivery.
#include "node_diagnostics.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using lookout::NodeDiagnostics;
int main() {
    using P=NodeDiagnostics::Plan;using L=NodeDiagnostics::Level;
    char label[24],value[24];
    NodeDiagnostics n;
    n.id[0]=0x02;n.id[1]=0xAB;n.id[2]=0x0C;n.build=5;n.ageMs=2400;
    n.askedChannels=12;n.askedDwellMs=110;n.askedActive=true;n.askedSum=0x1234;
    n.appliedChannels=12;n.appliedDwellMs=110;n.appliedActive=true;n.appliedSum=0x1234;n.detailed=true;
    n.held=14;n.heldMost=160;n.delivered=5000;n.retries=31;
    assert(n.plan()==P::Applied && n.freshness()==L::Good && n.queue()==L::Good && n.delivery()==L::Good);
    n.nameLine(label,value,sizeof label);assert(!std::strcmp(label,"NODE 02:AB:0C") && !std::strcmp(value,"2 S AGO"));
    n.planLine(label,value,sizeof label);assert(!std::strcmp(label,"12 CH 110 MS") && !std::strcmp(value,"AS ASKED"));
    n.queueLine(label,value,sizeof label);assert(!std::strcmp(label,"QUEUE 14/160") && !std::strcmp(value,"DROP 0"));
    n.deliveryLine(label,value,sizeof label);assert(!std::strcmp(label,"GAVE UP 0") && !std::strcmp(value,"RETRY 31"));
    // The same count of channels but other channels, another stay or another mode: not yet applied.
    NodeDiagnostics other=n;other.appliedSum=0x1235;assert(other.plan()==P::Pending);
    other=n;other.appliedDwellMs=150;assert(other.plan()==P::Pending);
    other=n;other.appliedActive=false;assert(other.plan()==P::Pending);
    other.planLine(label,value,sizeof label);assert(!std::strcmp(label,"12 CH 110 MS QUIET") && !std::strcmp(value,"NOT YET"));
    other=n;other.appliedChannels=37;assert(other.plan()==P::Pending);
    other.planLine(label,value,sizeof label);assert(!std::strcmp(value,"ASKED 12"));
    other=n;other.retries=23456;other.dropped=1234567;other.queueLine(label,value,sizeof label);assert(!std::strcmp(value,"DROP 1M"));
    other.deliveryLine(label,value,sizeof label);assert(!std::strcmp(value,"RETRY 23K"));
    // Nothing asked of it yet: nothing to compare.
    other=n;other.askedChannels=0;assert(other.plan()==P::Unknown);
    other.planLine(label,value,sizeof label);assert(!std::strcmp(value,"NOT ASKED"));
    // A node from before the details: the count can differ, but a match proves nothing, and
    // the queue is said to be unreported rather than shown as empty.
    NodeDiagnostics old=n;old.detailed=false;old.build=4;old.notDelivered=7;
    assert(old.plan()==P::Unknown && old.queue()==L::Unknown && old.delivery()==L::Watch);
    old.planLine(label,value,sizeof label);assert(!std::strcmp(label,"12 CH") && !std::strcmp(value,"BUILD 4"));
    old.queueLine(label,value,sizeof label);assert(!std::strcmp(label,"QUEUE") && !std::strcmp(value,"UNKNOWN"));
    old.deliveryLine(label,value,sizeof label);assert(!std::strcmp(label,"GAVE UP 7") && !std::strcmp(value,"UNKNOWN"));
    old.appliedChannels=37;assert(old.plan()==P::Pending);
    // Freshness: a report every two and a half seconds; two missed is worth a look, gone at fifteen.
    n.ageMs=5999;assert(n.freshness()==L::Good);n.ageMs=6000;assert(n.freshness()==L::Watch);
    n.ageMs=15000;assert(n.freshness()==L::Bad);
    n.ageMs=180000;n.nameLine(label,value,sizeof label);assert(!std::strcmp(value,"3 MIN AGO"));
    // The queue: three quarters full is worth a look, anything dropped is bad.
    n.held=120;assert(n.queue()==L::Watch);n.held=119;assert(n.queue()==L::Good);n.dropped=1;assert(n.queue()==L::Bad);
    // Every label fits the page's 23 characters and every value but the age its nine, at the largest figures.
    n.id[0]=n.id[1]=n.id[2]=0xFF;n.ageMs=0xFFFFFFFFu;n.appliedChannels=n.askedChannels=64;n.appliedDwellMs=n.askedDwellMs=2000;n.appliedActive=false;n.appliedSum=1;
    n.held=n.heldMost=65535;n.dropped=n.retries=n.notDelivered=0xFFFFFFFFu;
    for(int line=0;line<4;++line) {
        char wide[64],wideValue[64];
        if(line==0)n.nameLine(wide,wideValue,sizeof wide);else if(line==1)n.planLine(wide,wideValue,sizeof wide);else if(line==2)n.queueLine(wide,wideValue,sizeof wide);else n.deliveryLine(wide,wideValue,sizeof wide);
        assert(std::strlen(wide)<=23 && (line==0 || std::strlen(wideValue)<=9));
    }
    // A node asked to listen for Bluetooth: no channels, and the line says so.
    NodeDiagnostics wifi;wifi.build=9;wifi.askedChannels=12;wifi.askedDwellMs=110;wifi.askedActive=true;wifi.askedSum=7;wifi.detailed=true;wifi.appliedActive=true;
    NodeDiagnostics blue=wifi;blue.askedBluetooth=true;blue.askedChannels=0;blue.askedActive=true;
    blue.appliedBluetooth=false;blue.appliedChannels=12;blue.appliedDwellMs=110;blue.appliedActive=true;blue.detailed=true;
    assert(blue.plan()==P::Pending);
    blue.planLine(label,value,sizeof label);assert(!std::strcmp(label,"12 CH 110 MS") && !std::strcmp(value,"ASKED BT"));
    blue.appliedBluetooth=true;blue.appliedChannels=0;
    assert(blue.plan()==P::Applied);
    blue.planLine(label,value,sizeof label);assert(!std::strcmp(label,"BLUETOOTH") && !std::strcmp(value,"AS ASKED"));
    blue.appliedActive=false;assert(blue.plan()==P::Pending);
    blue.planLine(label,value,sizeof label);assert(!std::strcmp(label,"BLUETOOTH QUIET") && !std::strcmp(value,"NOT YET"));
    blue.detailed=false;assert(blue.plan()==P::Unknown);
    // Asked for channels again while it still listens for Bluetooth: not yet.
    blue=wifi;blue.appliedBluetooth=true;blue.appliedChannels=0;assert(blue.plan()==P::Pending);
    blue.planLine(label,value,sizeof label);assert(!std::strcmp(label,"BLUETOOTH") && !std::strcmp(value,"ASKED 12"));

    // How warm its chip is: the figure for the table and with its unit for the node's page; a node that has
    // not said has a dash and UNKNOWN, whatever was left in the figure. Each fits a table cell of seven characters.
    NodeDiagnostics warm;char cell[8],fact[24];
    warm.chipCelsius=47;warm.chipCell(cell,sizeof cell);warm.chipFact(fact,sizeof fact);assert(!std::strcmp(cell,"-") && !std::strcmp(fact,"UNKNOWN"));
    warm.chipSaid=true;warm.chipCell(cell,sizeof cell);warm.chipFact(fact,sizeof fact);assert(!std::strcmp(cell,"117") && !std::strcmp(fact,"117 F"));   // 116.6, to the nearest.
    warm.chipCelsius=0;warm.chipCell(cell,sizeof cell);warm.chipFact(fact,sizeof fact);assert(!std::strcmp(cell,"32") && !std::strcmp(fact,"32 F"));       // Freezing is a reading, not a blank.
    warm.chipCelsius=-128;warm.chipCell(cell,sizeof cell);warm.chipFact(fact,sizeof fact);assert(!std::strcmp(cell,"-198") && !std::strcmp(fact,"-198 F"));
    assert(NodeDiagnostics::fahrenheit(100)==212 && NodeDiagnostics::fahrenheit(-40)==-40 && NodeDiagnostics::fahrenheit(38)==100 && NodeDiagnostics::fahrenheit(52)==126 &&
           NodeDiagnostics::fahrenheit(-3)==27 && NodeDiagnostics::fahrenheit(1)==34 && NodeDiagnostics::fahrenheit(-1)==30);
    warm.chipCelsius=127;warm.chipCell(cell,sizeof cell);assert(!std::strcmp(cell,"261"));

    std::printf("node diagnostics: asked against applied, freshness, queue and delivery read as designed; every line fits; a chip's temperature, or that none was said\n");
}
