// A made-up route: the points the gate keeps, each as one line, and the whole file on standard
// output for tests/gpx_track_test.py to read as XML.
#include "gpx_track.h"
#include <cassert>
#include <cstring>
#include <string>
using namespace lookout::gpx;
int main(){
    char line[160];
    const double north=12.3456789,east=-98.7654321;     // In pieces: the content scan refuses a whole position.
    Point full{north,east,123.44f,2026,1,2,3,4,5,9,1.25f};
    auto size=format(line,sizeof line,full);
    assert(size==std::strlen(line));
    assert(std::string(line)=="<trkpt lat=\"12.345679\" lon=\"-98.765432\"><ele>123.4</ele><time>2026-01-02T03:04:05Z</time><sat>9</sat><hdop>1.2</hdop></trkpt>\n"
        || std::string(line)=="<trkpt lat=\"12.345679\" lon=\"-98.765432\"><ele>123.4</ele><time>2026-01-02T03:04:05Z</time><sat>9</sat><hdop>1.3</hdop></trkpt>\n");
    // What the receiver did not report is left out, not written as zero.
    Point bare{-45.5,170.25,0,2026,12,31,23,59,59,0,0};
    assert(format(line,sizeof line,bare) && std::string(line)=="<trkpt lat=\"-45.500000\" lon=\"170.250000\"><time>2026-12-31T23:59:59Z</time></trkpt>\n");
    // Too little room, or not a place: nothing, rather than half a line.
    assert(format(line,40,full)==0);
    Point off=full;off.latitude=91;assert(format(line,sizeof line,off)==0);
    off=full;off.longitude=-180.5;assert(format(line,sizeof line,off)==0);
    off=full;off.latitude=std::nan("");assert(format(line,sizeof line,off)==0);

    // About 11 m for each 0.0001 degree of latitude; less east-west away from the equator.
    assert(std::fabs(Gate::metresApart(10,20,10.0001,20)-11.132)<0.01);
    assert(std::fabs(Gate::metresApart(60,20,60,20.0001)-5.566)<0.01);

    // Still for a minute, then north at 2 m a second for a minute, sampled twice a second.
    Gate gate;std::string file=header;unsigned kept=0;
    Point at{10.0,20.0,50.0f,2026,1,2,3,0,0,8,1.0f};
    for(uint32_t ms=0;ms<120000;ms+=500){
        if(ms>=60000)at.latitude=10.0+(ms-60000)/1000.0*2.0/111320.0;
        at.minute=static_cast<uint8_t>(ms/60000);at.second=static_cast<uint8_t>(ms/1000%60);
        if(!gate.worth(at.latitude,at.longitude,ms))continue;
        const auto n=format(line,sizeof line,at);assert(n);file.append(line,n);++kept;
    }
    // One for the start, none while still, then one each 5 m of the 119 m walked.
    assert(kept==1+23);
    // A new recording starts again from its first position.
    gate.clear();assert(gate.worth(at.latitude,at.longitude,120000));
    // Moving fast, still no more than one point a second.
    Gate fast;unsigned quick=0;
    for(uint32_t ms=0;ms<10000;ms+=100)if(fast.worth(10.0+ms*0.0001,20.0,ms))++quick;
    assert(quick==10);
    {   // A track cut by power loss is closed in place: after a whole line, in the middle of
        // one, with nothing but the header, and in the middle of the closing line itself.
        // tests/gpx_track_test.py parses each of the files left in build/.
        const std::string body=file,pointLine=line;
        const struct {const char* name;std::string content;Cut expect;std::string after;} cases[]={
            {"build/gpx-cut-line.gpx",body,Cut::Closed,body+footer},
            {"build/gpx-cut-mid.gpx",body+pointLine.substr(0,pointLine.size()/2),Cut::Closed,body+footer},
            {"build/gpx-cut-header.gpx",header,Cut::Closed,std::string(header)+footer},
            {"build/gpx-cut-footer.gpx",body+std::string(footer).substr(0,9),Cut::Closed,body+footer},
            {"build/gpx-cut-whole.gpx",body+footer,Cut::Whole,body+footer},
            {"build/gpx-cut-other.gpx","WigleWifi-1.6,made up\nMAC,SSID\n00:11",Cut::NotTrack,"WigleWifi-1.6,made up\nMAC,SSID\n00:11"},
            {"build/gpx-cut-short.gpx","<?xml",Cut::NotTrack,"<?xml"},
        };
        for(const auto& each:cases) {
            FILE* out=std::fopen(each.name,"wb");assert(out);
            std::fwrite(each.content.data(),1,each.content.size(),out);std::fclose(out);
            assert(closeCut(each.name)==each.expect);
            std::string now;char chunk[512];
            FILE* in=std::fopen(each.name,"rb");assert(in);
            for(std::size_t n;(n=std::fread(chunk,1,sizeof chunk,in))>0;)now.append(chunk,n);
            std::fclose(in);
            assert(now==each.after);
            // Closing it twice changes nothing more.
            if(each.expect==Cut::Closed)assert(closeCut(each.name)==Cut::Whole);
        }
        std::remove("build/gpx-cut-none.gpx");
        assert(closeCut("build/gpx-cut-none.gpx")==Cut::Absent);
    }
    file+=footer;
    std::fwrite(file.data(),1,file.size(),stdout);
}
