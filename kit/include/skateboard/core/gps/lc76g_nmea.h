#pragma once
// Core: the LC76G GPS module's sentences, read strictly. Brought from an earlier project by the same
// author on November 12, 2026, where it was written and tested. The
// code is unchanged but for its namespace. It knows no serial port and no board: the caller
// feeds it bytes and receive times.
//
// It reads one receiver family at a time, the LC76G unless told otherwise. The ATGM336H (AT6558,
// the CASIC protocol) was added from its maker's documents and one published capture, with no
// module on the bench: what differs for it is marked `atgm` below, and nothing is looser for the LC76G.

// Host-only LC76G NMEA 4.10 subset. No I/O, allocation, sentence joining or clock mapping.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace skateboard::gps {
enum class State { Missing, Present, Invalid, Unresolved };
template<class T> struct Field { State state = State::Missing; T value{}; bool present() const { return state == State::Present; } };
enum class Outcome { Parsed, Unsupported, Malformed };
enum class Kind { Unknown, Rmc, Gga, Gst };
enum class Reason { None, Framing, Interrupted, TooLong, Checksum, FieldCount,
    FieldSyntax, FieldRange, UnsupportedMessage, UnsupportedTalker, UnsupportedVariant,
    DateWindowRequired, DateOutsideWindow, InvalidPolicy, LeapSecondNotRepresentable };
enum class Solution { Unknown, NoFix, Autonomous, Differential, Estimated };
enum class LeapPolicy { PreserveWithoutUnix };
// Whose sentences these are. Atgm336h: NMEA 4.0 as that module sends it unless told otherwise (an RMC
// that ends at its mode, with no navigational status) or 4.1 (with it), the talker BD, and the mode M.
enum class Receiver { Lc76g, Atgm336h };
struct Policy {
    // Inclusive, explicit window of at most 100 years; false never guesses a century.
    bool year_window_known;
    unsigned first_year, last_year;
    LeapPolicy leap_policy;
};
struct TimeOfDay { unsigned hour=0, minute=0, second=0, microsecond=0, decimal_digits=0; };
struct Date { unsigned day=0, month=0, two_digit_year=0; Field<unsigned> year; };
struct Rmc {
    char status=0, mode=0, navigation_status=0;   // navigation_status is 0 where the sentence has no such field.
    Field<double> speed_knots, course_degrees;
    Field<Date> date;
    // Reported receiver epoch only, NOT a valid association anchor or time guarantee.
    Field<uint64_t> reported_unix_us;
    Reason calendar_reason=Reason::None;
};
struct Gga {
    unsigned quality=0;
    Field<unsigned> satellites_used;
    Field<double> hdop_dimensionless, altitude_msl_m, geoid_separation_m;
};
struct Gst {
    // Standard deviations in meters, not confidence radii or guaranteed bounds.
    Field<double> range_rms_m, semi_major_stddev_m, semi_minor_stddev_m;
    // Raw orientation has no angular-range validation; not a validated error ellipse.
    Field<double> orientation_degrees, latitude_stddev_m, longitude_stddev_m, altitude_stddev_m;
};
struct Sentence {
    Outcome outcome=Outcome::Malformed;
    Reason reason=Reason::None;
    Kind kind=Kind::Unknown;
    char talker[3]{};
    uint64_t first_byte_received_us=0, last_byte_received_us=0;
    Field<TimeOfDay> epoch;
    Field<double> latitude_degrees, longitude_degrees;
    Solution solution=Solution::Unknown;
    Rmc rmc;
    Gga gga;
    Gst gst;
    bool gnss_epoch_reported() const {
        return outcome==Outcome::Parsed && kind==Kind::Rmc &&
            (solution==Solution::Autonomous || solution==Solution::Differential) && rmc.reported_unix_us.present();
    }
    bool gnss_position_reported() const {
        return outcome==Outcome::Parsed && (solution==Solution::Autonomous || solution==Solution::Differential)
            && latitude_degrees.present() && longitude_degrees.present();
    }
};
namespace detail {
struct Text { const char* p=nullptr; size_t n=0; };
inline bool equal(Text t, const char* s) { return std::strlen(s)==t.n && std::memcmp(t.p,s,t.n)==0; }
inline bool digit(char c) { return c>='0' && c<='9'; }
inline unsigned digits(const char* p, size_t n) { unsigned v=0; for(size_t i=0;i<n;++i) v=v*10+unsigned(p[i]-'0'); return v; }
inline bool all_digits(Text t) { for(size_t i=0;i<t.n;++i) if(!digit(t.p[i])) return false; return t.n!=0; }
inline int hex(char c) { if(digit(c)) return c-'0'; if(c>='A'&&c<='F') return c-'A'+10; if(c>='a'&&c<='f') return c-'a'+10; return -1; }
inline Reason number(Text t, Field<double>& out, bool signed_value=false) {
    if(!t.n) return Reason::None;
    size_t i=0; bool negative=false;
    if(t.p[0]=='-' && signed_value) { negative=true; ++i; }
    if(i==t.n || !digit(t.p[i])) return Reason::FieldSyntax;
    double v=0; unsigned before=0, after=0;
    while(i<t.n && digit(t.p[i])) { if(++before>9) return Reason::FieldRange; v=v*10+(t.p[i++]-'0'); }
    if(i<t.n && t.p[i]=='.') {
        ++i; double fraction=0, scale=1;
        while(i<t.n && digit(t.p[i])) { if(++after>9) return Reason::FieldRange; fraction=fraction*10+(t.p[i++]-'0'); scale*=10; }
        if(!after) return Reason::FieldSyntax;
        v+=fraction/scale;
    }
    if(i!=t.n) return Reason::FieldSyntax;
    out={State::Present,negative?-v:v}; return Reason::None;
}
inline Reason time(Text t, Field<TimeOfDay>& out) {
    if(!t.n) return Reason::None;
    if(t.n<6 || !all_digits({t.p,6})) return Reason::FieldSyntax;
    TimeOfDay x; x.hour=digits(t.p,2); x.minute=digits(t.p+2,2); x.second=digits(t.p+4,2);
    if(x.hour>23 || x.minute>59 || x.second>60) return Reason::FieldRange;
    if(t.n>6) {
        if(t.p[6]!='.' || t.n==7 || t.n>13 || !all_digits({t.p+7,t.n-7})) return Reason::FieldSyntax;
        x.decimal_digits=unsigned(t.n-7); x.microsecond=digits(t.p+7,t.n-7);
        for(unsigned i=x.decimal_digits;i<6;++i) x.microsecond*=10;
    }
    // Preserve :60 as reported, never normalize it to the next minute/day.
    out={State::Present,x}; return Reason::None;
}
inline bool leap(unsigned y) { return y%4==0 && (y%100!=0 || y%400==0); }
inline unsigned month_days(unsigned m, unsigned y) {
    const unsigned days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    return days[m-1]+(m==2 && leap(y)?1:0);
}
inline Reason date(Text t, Field<Date>& out, const Policy& p, Reason& calendar) {
    if(!t.n) return Reason::None;
    if(t.n!=6 || !all_digits(t)) return Reason::FieldSyntax;
    Date d; d.day=digits(t.p,2); d.month=digits(t.p+2,2); d.two_digit_year=digits(t.p+4,2);
    if(d.month<1 || d.month>12 || d.day<1 || d.day>month_days(d.month,2000+d.two_digit_year)) return Reason::FieldRange;
    d.year.state=State::Unresolved;
    if(!p.year_window_known) calendar=Reason::DateWindowRequired;
    else {
        unsigned y=p.first_year+(d.two_digit_year+100-p.first_year%100)%100;
        if(y>p.last_year) calendar=Reason::DateOutsideWindow;
        else { d.year={State::Present,y}; if(d.day>month_days(d.month,y)) return Reason::FieldRange; }
    }
    out={State::Present,d}; return Reason::None;
}
inline void unix_epoch(Sentence& s) {
    if(!s.rmc.date.present() || !s.epoch.present()) return;
    if(!s.rmc.date.value.year.present()) { s.rmc.reported_unix_us.state=State::Unresolved; return; }
    const auto& d=s.rmc.date.value; const auto& t=s.epoch.value;
    if(t.second==60) { s.rmc.reported_unix_us.state=State::Unresolved; s.rmc.calendar_reason=Reason::LeapSecondNotRepresentable; return; }
    uint64_t days=0;
    for(unsigned y=1970;y<d.year.value;++y) days+=leap(y)?366:365;
    for(unsigned m=1;m<d.month;++m) days+=month_days(m,d.year.value);
    days+=d.day-1;
    s.rmc.reported_unix_us={State::Present,((days*24+t.hour)*3600+t.minute*60+t.second)*1000000+t.microsecond};
}
inline Reason coordinate(Text value, Text hemisphere, bool latitude, Field<double>& out) {
    if(!value.n && !hemisphere.n) return Reason::None;
    const size_t before=latitude?4:5;
    if(value.n<before || !all_digits({value.p,before}) || hemisphere.n!=1) return Reason::FieldSyntax;
    const char h=hemisphere.p[0];
    if(latitude?(h!='N'&&h!='S'):(h!='E'&&h!='W')) return Reason::FieldSyntax;
    if(value.n>before && value.p[before]!='.') return Reason::FieldSyntax;
    Field<double> minutes;
    Reason r=number({value.p+before-2,value.n-before+2},minutes);
    if(r!=Reason::None) return r;
    const unsigned degrees=digits(value.p,before-2), limit=latitude?90:180;
    if(minutes.value>=60 || degrees>limit || (degrees==limit && minutes.value!=0)) return Reason::FieldRange;
    double v=degrees+minutes.value/60;
    out={State::Present,(h=='S'||h=='W')?-v:v}; return Reason::None;
}
inline Reason optional_unit(Text value, Text unit, Field<double>& out) {
    if(unit.n && !equal(unit,"M")) return Reason::FieldSyntax;
    if(value.n && !equal(unit,"M")) return Reason::FieldSyntax;
    return number(value,out,true);
}
inline Sentence fail(Sentence s, Outcome outcome, Reason reason) {
    // Failed sentences expose no partially decoded measurements.
    Sentence clean; clean.outcome=outcome; clean.reason=reason; clean.kind=s.kind;
    std::memcpy(clean.talker,s.talker,3);
    clean.first_byte_received_us=s.first_byte_received_us; clean.last_byte_received_us=s.last_byte_received_us;
    return clean;
}
inline Sentence parse(const char* wire, size_t length, const Policy& policy, uint64_t first, uint64_t last,
                      Receiver receiver=Receiver::Lc76g) {
    const bool atgm=receiver==Receiver::Atgm336h;
    Sentence s; s.first_byte_received_us=first; s.last_byte_received_us=last;
    auto bad=[&](Reason r){return fail(s,Outcome::Malformed,r);};
    if(length<7 || wire[0]!='$' || wire[length-2]!='\r' || wire[length-1]!='\n') return bad(Reason::Framing);
    const size_t star=length-5;
    if(wire[star]!='*' || hex(wire[star+1])<0 || hex(wire[star+2])<0) return bad(Reason::Framing);
    unsigned checksum=0;
    for(size_t i=1;i<star;++i) { if(wire[i]<' ' || wire[i]>'~' || wire[i]=='*') return bad(Reason::Framing); checksum^=unsigned(wire[i]); }
    if(checksum!=unsigned(hex(wire[star+1])*16+hex(wire[star+2]))) return bad(Reason::Checksum);
    size_t address_end=1;
    while(address_end<star && wire[address_end]!=',') ++address_end;
    const Text address{wire+1,address_end-1};
    if(address.n!=5 || (!equal({address.p+2,3},"RMC") &&
       !equal({address.p+2,3},"GGA") && !equal({address.p+2,3},"GST")))
        return fail(s,Outcome::Unsupported,Reason::UnsupportedMessage);
    Text f[16]; size_t count=0,start=1;
    for(size_t i=1;i<=star;++i) if(i==star || wire[i]==',') {
        if(count==16) return bad(Reason::FieldCount);
        f[count++]={wire+start,i-start}; start=i+1;
    }
    if(f[0].n!=5) return fail(s,Outcome::Unsupported,Reason::UnsupportedMessage);
    if(equal({f[0].p+2,3},"RMC")) s.kind=Kind::Rmc;
    else if(equal({f[0].p+2,3},"GGA")) s.kind=Kind::Gga;
    else if(equal({f[0].p+2,3},"GST")) s.kind=Kind::Gst;
    else return fail(s,Outcome::Unsupported,Reason::UnsupportedMessage);
    const Text talker{f[0].p,2}; std::memcpy(s.talker,talker.p,2);
    if(!equal(talker,"GP")&&!equal(talker,"GN")&&!equal(talker,"GL")&&!equal(talker,"GA")&&!equal(talker,"GB")&&
       !(atgm&&equal(talker,"BD"))) return fail(s,Outcome::Unsupported,Reason::UnsupportedTalker);
    // atgm: its RMC ends at the mode (13 fields) unless it has been set to NMEA 4.1 (14, as the LC76G's).
    const bool navigation=!(atgm && s.kind==Kind::Rmc && count==13);
    if(navigation && count!=(s.kind==Kind::Rmc?14u:s.kind==Kind::Gga?15u:9u)) return bad(Reason::FieldCount);
    if(policy.leap_policy!=LeapPolicy::PreserveWithoutUnix || (policy.year_window_known &&
       (policy.first_year<1970 || policy.last_year>9999 || policy.last_year<policy.first_year || policy.last_year-policy.first_year>99))) return bad(Reason::InvalidPolicy);
    Reason r=time(f[1],s.epoch); if(r!=Reason::None) return bad(r);
    if(s.kind==Kind::Rmc) {
        if(f[2].n!=1 || (f[2].p[0]!='A'&&f[2].p[0]!='V')) return bad(Reason::FieldSyntax);
        // atgm: the mode M (a position put in by hand) is seen from it before it knows the time, only beside the status V.
        const bool manual=atgm && f[12].n==1 && f[12].p[0]=='M' && f[2].p[0]=='V';
        if(!manual && (f[12].n!=1 || (f[12].p[0]!='A'&&f[12].p[0]!='D'&&f[12].p[0]!='E'&&f[12].p[0]!='N'))) return fail(s,Outcome::Unsupported,Reason::UnsupportedVariant);
        if(f[10].n || f[11].n || (navigation && !equal(f[13],"V"))) return fail(s,Outcome::Unsupported,Reason::UnsupportedVariant);
        s.rmc.status=f[2].p[0]; s.rmc.mode=f[12].p[0]; s.rmc.navigation_status=navigation?'V':0;
        s.solution=s.rmc.status=='V'||s.rmc.mode=='N'?Solution::NoFix:s.rmc.mode=='A'?Solution::Autonomous:s.rmc.mode=='D'?Solution::Differential:Solution::Estimated;
        r=coordinate(f[3],f[4],true,s.latitude_degrees); if(r!=Reason::None) return bad(r);
        r=coordinate(f[5],f[6],false,s.longitude_degrees); if(r!=Reason::None) return bad(r);
        r=number(f[7],s.rmc.speed_knots); if(r!=Reason::None) return bad(r);
        r=number(f[8],s.rmc.course_degrees); if(r!=Reason::None) return bad(r);
        // atgm: its maker's example gives the course to a thousandth, so the bound is the circle, not the LC76G's last figure.
        if(s.rmc.course_degrees.present() && (atgm?s.rmc.course_degrees.value>=360:s.rmc.course_degrees.value>359.99)) return bad(Reason::FieldRange);
        r=date(f[9],s.rmc.date,policy,s.rmc.calendar_reason); if(r!=Reason::None) return bad(r);
        unix_epoch(s);
    } else if(s.kind==Kind::Gga) {
        if(f[6].n!=1 || !digit(f[6].p[0])) return bad(Reason::FieldSyntax);
        s.gga.quality=unsigned(f[6].p[0]-'0');
        if(s.gga.quality!=0&&s.gga.quality!=1&&s.gga.quality!=2&&s.gga.quality!=6) return fail(s,Outcome::Unsupported,Reason::UnsupportedVariant);
        if(f[13].n || f[14].n) return fail(s,Outcome::Unsupported,Reason::UnsupportedVariant);
        s.solution=s.gga.quality==0?Solution::NoFix:s.gga.quality==1?Solution::Autonomous:s.gga.quality==2?Solution::Differential:Solution::Estimated;
        r=coordinate(f[2],f[3],true,s.latitude_degrees); if(r!=Reason::None) return bad(r);
        r=coordinate(f[4],f[5],false,s.longitude_degrees); if(r!=Reason::None) return bad(r);
        if(f[7].n) { if(f[7].n!=2 || !all_digits(f[7])) return bad(Reason::FieldSyntax); s.gga.satellites_used={State::Present,digits(f[7].p,2)}; }
        r=number(f[8],s.gga.hdop_dimensionless); if(r!=Reason::None) return bad(r);
        if(s.gga.hdop_dimensionless.present() && s.gga.hdop_dimensionless.value==99.99) s.gga.hdop_dimensionless.state=State::Invalid;
        // atgm: with no fix it sends 25.5 where the LC76G sends 99.99 (from the capture, not its maker's documents).
        if(atgm && s.gga.quality==0 && s.gga.hdop_dimensionless.present() && s.gga.hdop_dimensionless.value==25.5) s.gga.hdop_dimensionless.state=State::Invalid;
        r=optional_unit(f[9],f[10],s.gga.altitude_msl_m); if(r!=Reason::None) return bad(r);
        r=optional_unit(f[11],f[12],s.gga.geoid_separation_m); if(r!=Reason::None) return bad(r);
    } else {
        Field<double>* values[]={&s.gst.range_rms_m,&s.gst.semi_major_stddev_m,&s.gst.semi_minor_stddev_m,
            &s.gst.orientation_degrees,&s.gst.latitude_stddev_m,&s.gst.longitude_stddev_m,&s.gst.altitude_stddev_m};
        for(unsigned i=0;i<7;++i) { r=number(f[i+2],*values[i]); if(r!=Reason::None) return bad(r); }
        // No date, fix status, confidence probability or time mapping is supplied by GST.
    }
    if(s.solution==Solution::NoFix) {
        // Keep reported payload for diagnostics, but never mark warning/no-fix data valid.
        auto invalidate=[](auto& f){if(f.present()) f.state=State::Invalid;};
        invalidate(s.latitude_degrees); invalidate(s.longitude_degrees);
        invalidate(s.rmc.speed_knots); invalidate(s.rmc.course_degrees);
        invalidate(s.rmc.reported_unix_us);
        invalidate(s.gga.altitude_msl_m); invalidate(s.gga.geoid_separation_m);
    }
    s.outcome=Outcome::Parsed; return s;
}
} // namespace detail

class Parser {
public:
    static constexpr size_t max_sentence_bytes=256;
    explicit Parser(Policy p, Receiver r=Receiver::Lc76g): policy_(p), receiver_(r) {}
    // Call once per byte, in receive order. Timestamps are caller-provided receive times,
    // never measurement times. A true return supplies one owned result (including errors).
    bool push(char byte, uint64_t received_us, Sentence& out) {
        if(byte=='$') {
            const bool interrupted=active_ && !discard_;
            const uint64_t previous_first=first_;
            active_=true; discard_=false; size_=1; wire_[0]='$'; first_=received_us; last_=received_us;
            if(interrupted) { out=error(Reason::Interrupted,previous_first,received_us); return true; }
            return false;
        }
        if(!active_) return false;
        if(discard_) { if(byte=='\n') active_=false; return false; }
        if(received_us<last_) { out=error(Reason::Framing,first_,received_us); discard_=true; return true; }
        last_=received_us;
        if(size_==max_sentence_bytes) { out=error(Reason::TooLong,first_,received_us); discard_=true; if(byte=='\n') active_=false; return true; }
        wire_[size_++]=byte;
        if(byte=='\n') { active_=false; out=detail::parse(wire_,size_,policy_,first_,received_us,receiver_); return true; }
        return false;
    }
    // Explicit end-of-input flush; ordinary chunk boundaries must NOT call finish().
    bool finish(Sentence& out) {
        const bool incomplete=active_&&!discard_; active_=false; discard_=false;
        if(incomplete) out=error(Reason::Framing,first_,last_);
        return incomplete;
    }
private:
    static Sentence error(Reason reason,uint64_t first,uint64_t last) {
        Sentence s; s.reason=reason; s.first_byte_received_us=first; s.last_byte_received_us=last; return s;
    }
    Policy policy_; Receiver receiver_; char wire_[max_sentence_bytes]{}; size_t size_=0;
    bool active_=false,discard_=false; uint64_t first_=0,last_=0;
};
} // namespace skateboard::gps
