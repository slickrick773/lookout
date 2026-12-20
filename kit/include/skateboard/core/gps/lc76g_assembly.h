#pragma once
// Core: groups the LC76G's sentences into one report per epoch. Brought from an earlier project
// by the same author on November 12, 2026, unchanged but for its namespace and include. See lc76g_nmea.h.

// Host-only, strict RMC-first receiver reports. No association Fix/Anchor construction.
#include "skateboard/core/gps/lc76g_nmea.h"
#include <initializer_list>

namespace skateboard::gps::assembly {
using skateboard::gps::Sentence;
using skateboard::gps::Kind;
using skateboard::gps::Outcome;
using skateboard::gps::Solution;
using skateboard::gps::State;
struct Context {
    uint64_t boot, generation, clock_epoch, provider;
    bool operator==(const Context& other) const {
        return boot==other.boot && generation==other.generation &&
            clock_epoch==other.clock_epoch && provider==other.provider;
    }
};
enum class Talker { GP, GL, GA, GB, GN };
struct Policy {
    uint32_t version;
    Talker talker;
    uint64_t max_receive_span_us;
    // Exact epochs, coordinates and solution categories; RMC first. No fuzzy joins.
};
enum class Issue : uint64_t {
    MissingRmc=1ULL<<0, MissingGga=1ULL<<1, MissingGst=1ULL<<2,
    DateUnavailable=1ULL<<3, EpochUnavailable=1ULL<<4, NoFix=1ULL<<5,
    Estimated=1ULL<<6, PositionUnavailable=1ULL<<7, EpochMismatch=1ULL<<8,
    TalkerMismatch=1ULL<<9, ReceiveWindowExceeded=1ULL<<10, Duplicate=1ULL<<11,
    EpochRegression=1ULL<<12, InputOrder=1ULL<<13, ContextMismatch=1ULL<<14,
    StreamBreak=1ULL<<15, Unsupported=1ULL<<16, InvalidTypedInput=1ULL<<17,
    PositionConflict=1ULL<<18, SolutionConflict=1ULL<<19, ResetRequired=1ULL<<20,
    InvalidPolicy=1ULL<<21, ResetNeedsNewContext=1ULL<<22, Closed=1ULL<<23
};
enum class Close { NextRmc, Timeout, EndOfInput, Rejected, NoFix, ContextReset };
struct Input { Context context; uint64_t sequence; Sentence sentence; };
struct Part { bool present=false; uint64_t sequence=0; Sentence sentence; };
struct Report {
    Context context{};
    uint32_t policy_version=0;
    Part rmc,gga,gst,trigger;
    uint64_t issues=0;
    Close closed_by=Close::Rejected;
    bool has(Issue issue) const { return (issues&static_cast<uint64_t>(issue))!=0; }
    bool coherent_gnss_report() const {
        // Optional GST absence is the only allowed issue. No accuracy/timing claim.
        return rmc.present && gga.present && (issues&~static_cast<uint64_t>(Issue::MissingGst))==0;
    }
};
struct Batch { Report reports[2]; size_t count=0; };
namespace detail {
inline void add(Report& r,Issue i) { r.issues|=static_cast<uint64_t>(i); }
inline const char* talker(Talker t) {
    switch(t){case Talker::GP:return "GP";case Talker::GL:return "GL";case Talker::GA:return "GA";
        case Talker::GB:return "GB";case Talker::GN:return "GN";} return "";
}
inline bool epoch_equal(const Sentence& a,const Sentence& b) {
    if(!a.epoch.present() || !b.epoch.present()) return false;
    const auto& x=a.epoch.value;const auto& y=b.epoch.value;
    return x.hour==y.hour&&x.minute==y.minute&&x.second==y.second&&x.microsecond==y.microsecond;
}
inline bool dated(const Sentence& s) {
    return s.kind==Kind::Rmc && s.epoch.present() && s.epoch.value.second<60 &&
        s.rmc.date.present() && s.rmc.date.value.year.present() &&
        (s.rmc.reported_unix_us.state==State::Present || s.rmc.reported_unix_us.state==State::Invalid);
}
inline bool coordinate_ok(const skateboard::gps::Field<double>& f,double limit) {
    return !f.present() || (std::isfinite(f.value)&&f.value>=-limit&&f.value<=limit);
}
// Defensive semantic checks, not a replacement for checksum/lexical parsing.
// The caller must supply actual parser outputs, never hand-built trusted fixes.
inline bool shape(const Sentence& s) {
    if(s.first_byte_received_us>s.last_byte_received_us) return false;
    if(s.kind!=Kind::Rmc&&s.kind!=Kind::Gga&&s.kind!=Kind::Gst) return false;
    if(s.epoch.present()) {
        const auto& t=s.epoch.value;
        if(t.hour>23||t.minute>59||t.second>60||t.microsecond>=1000000||t.decimal_digits>6) return false;
        unsigned quantum=1;for(unsigned i=t.decimal_digits;i<6;++i) quantum*=10;
        if(t.microsecond%quantum) return false;
    }
    if(!coordinate_ok(s.latitude_degrees,90)||!coordinate_ok(s.longitude_degrees,180)) return false;
    if(s.kind==Kind::Rmc) {
        if((s.rmc.status!='A'&&s.rmc.status!='V') || s.rmc.navigation_status!='V') return false;
        const char m=s.rmc.mode;
        if(m!='A'&&m!='D'&&m!='E'&&m!='N') return false;
        const auto expected=s.rmc.status=='V'||m=='N'?Solution::NoFix:m=='A'?Solution::Autonomous:m=='D'?Solution::Differential:Solution::Estimated;
        if(s.solution!=expected) return false;
        if(s.rmc.date.present()) {
            const auto& d=s.rmc.date.value;
            if(d.month<1||d.month>12||d.two_digit_year>99||d.day<1||d.day>31) return false;
            if(d.year.present()) {
                if(d.year.value<1970||d.year.value>9999||d.year.value%100!=d.two_digit_year||
                   d.day>skateboard::gps::detail::month_days(d.month,d.year.value)) return false;
            }
        }
        Sentence checked=s;checked.rmc.reported_unix_us={};skateboard::gps::detail::unix_epoch(checked);
        if(s.rmc.reported_unix_us.present() || s.rmc.reported_unix_us.state==State::Invalid) {
            if(!checked.rmc.reported_unix_us.present() || checked.rmc.reported_unix_us.value!=s.rmc.reported_unix_us.value) return false;
            if((s.solution==Solution::NoFix)!=(s.rmc.reported_unix_us.state==State::Invalid)) return false;
        }
    } else if(s.kind==Kind::Gga) {
        const unsigned q=s.gga.quality;if(q!=0&&q!=1&&q!=2&&q!=6) return false;
        const auto expected=q==0?Solution::NoFix:q==1?Solution::Autonomous:q==2?Solution::Differential:Solution::Estimated;
        if(s.solution!=expected) return false;
    } else if(s.solution!=Solution::Unknown) return false;
    if(s.solution==Solution::NoFix && (s.latitude_degrees.present()||s.longitude_degrees.present())) return false;
    return true;
}
inline void assess(Report& r) {
    if(!r.rmc.present) add(r,Issue::MissingRmc);
    if(!r.gga.present) add(r,Issue::MissingGga);
    if(!r.gst.present) add(r,Issue::MissingGst);
    if(r.rmc.present && !dated(r.rmc.sentence)) add(r,Issue::DateUnavailable);
    for(const Part* p:{&r.rmc,&r.gga,&r.gst}) if(p->present) {
        const auto& s=p->sentence;
        if(!s.epoch.present()) add(r,Issue::EpochUnavailable);
        if(s.solution==Solution::NoFix) add(r,Issue::NoFix);
        if(s.solution==Solution::Estimated) add(r,Issue::Estimated);
        if(s.kind!=Kind::Gst && !s.gnss_position_reported()) add(r,Issue::PositionUnavailable);
    }
    if(r.rmc.present&&r.gga.present) {
        const auto& a=r.rmc.sentence;const auto& b=r.gga.sentence;
        if(a.solution!=b.solution) add(r,Issue::SolutionConflict);
        if(a.latitude_degrees.present()&&a.longitude_degrees.present()&&b.latitude_degrees.present()&&b.longitude_degrees.present()&&
           (a.latitude_degrees.value!=b.latitude_degrees.value||a.longitude_degrees.value!=b.longitude_degrees.value)) add(r,Issue::PositionConflict);
    }
}
} // namespace detail

class Assembler {
public:
    Assembler(Context c,Policy p):context_(c),policy_(p) {}
    bool reset_required() const { return broken_; }
    Batch push(const Input& in) {
        Batch out;const auto& s=in.sentence;
        if(!(in.context==context_)) { standalone(out,in,Issue::ContextMismatch);return out; }
        if(!valid_policy()) { standalone(out,in,Issue::InvalidPolicy);return out; }
        if(closed_) { standalone(out,in,Issue::Closed);return out; }
        if(broken_) { standalone(out,in,Issue::ResetRequired);return out; }
        if(in.sequence==0 || in.sequence<=last_sequence_ || s.first_byte_received_us>s.last_byte_received_us ||
            (seen_receipt_&&s.first_byte_received_us<last_received_)) return break_stream(in,Issue::InputOrder,out);
        last_sequence_=in.sequence;last_received_=s.last_byte_received_us;seen_receipt_=true;
        // A sentence that begins after the window cannot change its completed report.
        // If it begins inside but ends outside, it cannot join; faults may still break
        // that open cycle. advance() may not pass an unfinished sentence's start.
        expire(out,s.first_byte_received_us);
        if(s.outcome==Outcome::Malformed) return break_stream(in,Issue::StreamBreak,out);
        if(s.outcome==Outcome::Unsupported) {
            if(s.reason==skateboard::gps::Reason::UnsupportedMessage || s.reason==skateboard::gps::Reason::UnsupportedTalker) {
                expire(out,s.last_byte_received_us);standalone(out,in,Issue::Unsupported);return out;
            }
            return break_stream(in,Issue::StreamBreak,out);
        }
        if(s.outcome!=Outcome::Parsed || !detail::shape(s)) return break_stream(in,Issue::InvalidTypedInput,out);
        const char* selected=detail::talker(policy_.talker);
        if(s.talker[0]!=selected[0]||s.talker[1]!=selected[1]||s.talker[2]!=0) {
            expire(out,s.last_byte_received_us);standalone(out,in,Issue::TalkerMismatch);return out;
        }
        if(s.kind==Kind::Rmc) {
            if(!detail::dated(s)) return break_stream(in,Issue::DateUnavailable,out);
            const uint64_t epoch=s.rmc.reported_unix_us.value;
            if(have_epoch_ && epoch<=last_epoch_) return break_stream(in,epoch==last_epoch_?Issue::Duplicate:Issue::EpochRegression,out);
            // Compare identity before closing, so a duplicate cannot bless a pending report.
            last_epoch_=epoch;have_epoch_=true;
            if(s.solution==Solution::NoFix) {
                expire(out,s.last_byte_received_us);
                if(active_) emit(out,Close::NextRmc);
                standalone(out,in,Issue::NoFix,Close::NoFix);return out;
            }
            expire(out,s.last_byte_received_us);
            if(active_) emit(out,Close::NextRmc);
            pending_=base(context_);pending_.rmc=part(in);active_=true;
            if(s.last_byte_received_us-s.first_byte_received_us>policy_.max_receive_span_us) {
                detail::add(pending_,Issue::ReceiveWindowExceeded);emit(out,Close::Timeout);
            }
            return out;
        }
        if(s.solution==Solution::NoFix) {
            // Only an open, matching, dated cycle supplies identity for a GGA invalidation.
            if(!active_ || !detail::epoch_equal(pending_.rmc.sentence,s) || expired(s.last_byte_received_us))
                return break_stream(in,Issue::NoFix,out);
            pending_.trigger=part(in);detail::add(pending_,Issue::NoFix);emit(out,Close::NoFix);return out;
        }
        expire(out,s.last_byte_received_us);
        if(!active_) { standalone(out,in,Issue::MissingRmc);return out; }
        if(!detail::epoch_equal(pending_.rmc.sentence,s)) return break_stream(in,Issue::EpochMismatch,out);
        Part& slot=s.kind==Kind::Gga?pending_.gga:pending_.gst;
        if(slot.present) return break_stream(in,Issue::Duplicate,out);
        slot=part(in);
        detail::assess(pending_);
        // assess is only terminal except here; clear derived missing flags before more arrivals.
        const bool conflict=pending_.has(Issue::PositionConflict)||pending_.has(Issue::SolutionConflict);
        pending_.issues=0;
        if(conflict) return break_stream(in,s.kind==Kind::Gga&&pending_.rmc.sentence.solution!=s.solution?Issue::SolutionConflict:Issue::PositionConflict,out);
        return out;
    }
    // Envelope watermark: all sentence/error outputs through now have been delivered,
    // and no in-progress sentence has a first byte before now. A byte-only watermark
    // is insufficient; do not advance past an unfinished parser frame's first byte.
    Batch advance(uint64_t now) {
        Batch out;
        if(closed_||broken_||!valid_policy()) return out;
        if(seen_receipt_&&now<last_received_) {
            broken_=true;
            if(!active_) {pending_=base(context_);active_=true;}
            detail::add(pending_,Issue::InputOrder);detail::add(pending_,Issue::ResetRequired);
            emit(out,Close::Rejected);return out;
        }
        seen_receipt_=true;last_received_=now;expire(out,now);return out;
    }
    Batch finish() { Batch out;if(active_) emit(out,Close::EndOfInput);closed_=true;return out; }
    Batch reset(Context next) {
        Batch out;
        if(next==context_) {
            Report r=base(context_);detail::add(r,Issue::ResetNeedsNewContext);detail::assess(r);out.reports[out.count++]=r;return out;
        }
        if(active_) {detail::add(pending_,Issue::ResetRequired);emit(out,Close::ContextReset);}
        context_=next;last_sequence_=0;last_received_=0;last_epoch_=0;
        have_epoch_=false;seen_receipt_=false;broken_=false;closed_=false;return out;
    }
private:
    bool valid_policy() const {
        return policy_.version!=0 && detail::talker(policy_.talker)[0]!=0 &&
            policy_.max_receive_span_us>0 && policy_.max_receive_span_us<UINT64_C(86400000000);
    }
    Report base(Context c) const {Report r;r.context=c;r.policy_version=policy_.version;return r;}
    static Part part(const Input& in) {return {true,in.sequence,in.sentence};}
    void standalone(Batch& out,const Input& in,Issue issue,Close close=Close::Rejected) const {
        Report r=base(in.context);r.closed_by=close;detail::add(r,issue);
        Part* slot=in.sentence.kind==Kind::Rmc?&r.rmc:in.sentence.kind==Kind::Gga?&r.gga:in.sentence.kind==Kind::Gst?&r.gst:&r.trigger;
        *slot=part(in);detail::assess(r);out.reports[out.count++]=r;
    }
    bool expired(uint64_t now) const {
        return active_ && now>=pending_.rmc.sentence.first_byte_received_us &&
            now-pending_.rmc.sentence.first_byte_received_us>policy_.max_receive_span_us;
    }
    void expire(Batch& out,uint64_t now) {
        if(expired(now)) emit(out,Close::Timeout);
    }
    void emit(Batch& out,Close why) {
        pending_.closed_by=why;detail::assess(pending_);out.reports[out.count++]=pending_;pending_={};active_=false;
    }
    Batch break_stream(const Input& in,Issue issue,Batch out) {
        broken_=true;
        if(active_) {
            pending_.trigger=part(in);detail::add(pending_,issue);detail::add(pending_,Issue::ResetRequired);emit(out,Close::Rejected);
        } else {
            standalone(out,in,issue);detail::add(out.reports[out.count-1],Issue::ResetRequired);
        }
        return out;
    }
    Context context_;Policy policy_;Report pending_;
    bool active_=false,broken_=false,closed_=false,seen_receipt_=false,have_epoch_=false;
    uint64_t last_sequence_=0,last_received_=0,last_epoch_=0;
};
} // namespace skateboard::gps::assembly
