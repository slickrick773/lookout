#pragma once
#include "skateboard/core/table_tracker.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
// Core: the journal. A journal is a stream of records, one per line of text,
// that says what a product heard and what became of it, in a form a reader can
// check. Core knows the format, how to write a record into a buffer, and how
// to read a stream strictly; the product decides when a session opens and
// closes, where the lines go, and what a verdict is worth. See
// docs/JOURNAL_READER.md for what the reader accepts.
//
// A record:   J1,<session>,<sequence>,<kind>,<status>,<fields>\n
//   session   the product's number for this session (for an always-on product, a window)
//   sequence  1 for the session's open record, rising by one per record
//   kind      open | pass | close
//   status    measured | design | unknown: how the figures in this record were come by
//   open      at_ms=<clock>
//   pass      source=<name>,heard=<n>,kept=<n>,over=<n>,updated=<n>,added=<n>,refused=<n>,
//             balanced=<0|1>,before=unknown
//   close     records=<n>, the number of records in the session, this one included
// A figure the device cannot know is the word unknown, never a number. `before` is what the
// radio or its driver let fall before any of this code ran; it is always unknown.
namespace skateboard::core {
enum class JournalStatus : uint8_t {Measured,Design,Unknown};
inline const char* journalStatusWord(JournalStatus s) {return s==JournalStatus::Measured?"measured":s==JournalStatus::Design?"design":"unknown";}

// Writes one session's records, each into a buffer the caller gives. No allocation, no
// clock, no card: the caller hands the line on. Each call returns the line's length, or 0
// if it did not fit, in which case nothing is counted and the same call can be made again.
class JournalWriter {
public:
    static constexpr std::size_t lineMost=192;                   // A record is shorter than this.
    bool isOpen() const {return open_;}
    uint32_t session() const {return session_;}
    uint32_t records() const {return sequence_;}                 // Written so far in this session.
    std::size_t open(char* out,std::size_t capacity,uint32_t session,uint32_t atMs,JournalStatus status=JournalStatus::Measured) {
        const int n=std::snprintf(out,capacity,"J1,%lu,1,open,%s,at_ms=%lu\n",static_cast<unsigned long>(session),journalStatusWord(status),static_cast<unsigned long>(atMs));
        if(n<=0 || static_cast<std::size_t>(n)>=capacity)return 0;
        session_=session;sequence_=1;open_=true;
        return static_cast<std::size_t>(n);
    }
    std::size_t pass(char* out,std::size_t capacity,const char* source,const PassCounts& c,JournalStatus status=JournalStatus::Measured) {
        if(!open_)return 0;
        const int n=std::snprintf(out,capacity,"J1,%lu,%lu,pass,%s,source=%s,heard=%lu,kept=%lu,over=%lu,updated=%lu,added=%lu,refused=%lu,balanced=%d,before=unknown\n",
                                  static_cast<unsigned long>(session_),static_cast<unsigned long>(sequence_+1),journalStatusWord(status),source,
                                  static_cast<unsigned long>(c.heard),static_cast<unsigned long>(c.kept),static_cast<unsigned long>(c.over),
                                  static_cast<unsigned long>(c.updated),static_cast<unsigned long>(c.added),static_cast<unsigned long>(c.refused),c.balanced()?1:0);
        if(n<=0 || static_cast<std::size_t>(n)>=capacity)return 0;
        ++sequence_;
        return static_cast<std::size_t>(n);
    }
    std::size_t close(char* out,std::size_t capacity,JournalStatus status=JournalStatus::Measured) {
        if(!open_)return 0;
        const int n=std::snprintf(out,capacity,"J1,%lu,%lu,close,%s,records=%lu\n",static_cast<unsigned long>(session_),static_cast<unsigned long>(sequence_+1),
                                  journalStatusWord(status),static_cast<unsigned long>(sequence_+1));
        if(n<=0 || static_cast<std::size_t>(n)>=capacity)return 0;
        ++sequence_;open_=false;
        return static_cast<std::size_t>(n);
    }
private:
    uint32_t session_=0,sequence_=0;bool open_=false;
};

// The strict reader. A desk tool: it allocates, and is not for the device. Give it the
// journal's files in name order, each from beginFile() to endFile(), then endStream().
class JournalReader {
public:
    enum class Verdict : uint8_t {Sealed,Unsealed,Torn,Rejected};
    struct Session {
        uint32_t id=0;Verdict verdict=Verdict::Unsealed;
        uint32_t records=0,repeats=0;            // Accepted, and accepted again as identical copies.
        uint32_t passes=0;
        uint32_t at=0;                           // For Rejected and Torn: the sequence number the reader wanted when it stopped.
        std::string reason;                      // For Rejected and Torn.
    };
    void beginFile() {firstLine_=true;partial_.clear();}
    void feed(const char* bytes,std::size_t count) {
        for(std::size_t i=0;i<count;++i) {
            if(bytes[i]!='\n'){partial_.push_back(bytes[i]);continue;}
            line(partial_,true);partial_.clear();firstLine_=false;
        }
    }
    // The end of a file. A last line with no terminator is where a write was refused: it is
    // not a record, and the next file, if there is one, starts again from before it.
    void endFile() {
        if(!partial_.empty())++cutTails_;
        partial_.clear();
    }
    void endStream() {
        if(current_>=0 && !done_){sessions_[static_cast<std::size_t>(current_)].verdict=stopped_?sessions_[static_cast<std::size_t>(current_)].verdict:Verdict::Unsealed;}
        current_=-1;
    }
    const std::vector<Session>& sessions() const {return sessions_;}
    uint32_t orphans() const {return orphans_;}                  // Whole records that belonged to no session in progress.
    uint32_t cutHeads() const {return cutHeads_;}                // Files that opened part way through a line.
    uint32_t cutTails() const {return cutTails_;}                // Files that ended part way through a line.
    static const char* word(Verdict v) {return v==Verdict::Sealed?"SEALED":v==Verdict::Unsealed?"UNSEALED":v==Verdict::Torn?"TORN":"REJECTED";}

private:
    struct Record {
        uint32_t session=0,sequence=0;char kind=0;       // o, p or c.
        bool known[6]={};uint32_t value[6]={};           // heard, kept, over, updated, added, refused.
        int balanced=-1;uint32_t records=0;bool hasRecords=false;
    };
    static bool number(const std::string& text,uint32_t& out) {
        if(text.empty() || text.size()>10)return false;
        uint64_t v=0;
        for(const char c:text){if(c<'0' || c>'9')return false;v=v*10+static_cast<uint64_t>(c-'0');}
        if(v>0xFFFFFFFFull)return false;
        out=static_cast<uint32_t>(v);return true;
    }
    static bool parse(const std::string& text,Record& r) {
        std::vector<std::string> parts;std::size_t from=0;
        for(;;){const std::size_t at=text.find(',',from);parts.push_back(text.substr(from,at==std::string::npos?at:at-from));if(at==std::string::npos)break;from=at+1;}
        if(parts.size()<6 || parts[0]!="J1" || !number(parts[1],r.session) || !number(parts[2],r.sequence) || !r.sequence)return false;
        if(parts[3]=="open")r.kind='o';else if(parts[3]=="pass")r.kind='p';else if(parts[3]=="close")r.kind='c';else return false;
        if(parts[4]!="measured" && parts[4]!="design" && parts[4]!="unknown")return false;
        static const char* const names[6]={"heard","kept","over","updated","added","refused"};
        bool seen[6]={};bool sawSource=false,sawBefore=false,sawAt=false;
        for(std::size_t i=5;i<parts.size();++i) {
            const std::size_t eq=parts[i].find('=');
            if(eq==std::string::npos || eq==0)return false;
            const std::string key=parts[i].substr(0,eq),value=parts[i].substr(eq+1);
            bool taken=false;
            for(int k=0;k<6;++k)if(key==names[k]) {
                if(seen[k])return false;
                seen[k]=true;taken=true;
                if(value=="unknown")r.known[k]=false;
                else if(number(value,r.value[k]))r.known[k]=true;
                else return false;
            }
            if(taken)continue;
            if(key=="balanced"){if(value!="0" && value!="1")return false;r.balanced=value=="1";}
            else if(key=="records"){if(!number(value,r.records))return false;r.hasRecords=true;}
            else if(key=="source"){if(value.empty())return false;sawSource=true;}
            else if(key=="before"){if(value!="unknown")return false;sawBefore=true;}   // It is never a number.
            else if(key=="at_ms"){uint32_t ms=0;if(!number(value,ms))return false;sawAt=true;}
            else return false;                                    // A field the format does not have.
        }
        if(r.kind=='o')return sawAt;
        if(r.kind=='c')return r.hasRecords;
        for(int k=0;k<6;++k)if(!seen[k])return false;
        return sawSource && sawBefore && r.balanced>=0;
    }
    // The two sums, each only if every figure in it is known.
    static bool balanced(const Record& r) {
        const bool first=!(r.known[0] && r.known[1] && r.known[2]) || r.value[0]==r.value[1]+r.value[2];
        const bool second=!(r.known[1] && r.known[3] && r.known[4] && r.known[5]) || r.value[1]==r.value[3]+r.value[4]+r.value[5];
        return first && second;
    }
    void reject(const char* reason) {
        Session& s=sessions_[static_cast<std::size_t>(current_)];
        if(stopped_)return;
        s.verdict=Verdict::Rejected;s.reason=reason;s.at=expected_;stopped_=true;
    }
    void line(const std::string& text,bool) {
        Record r;
        if(!parse(text,r)) {
            if(firstLine_){++cutHeads_;return;}                  // A join may cut a line: the head of a file is let go.
            if(current_>=0 && !done_ && !stopped_) {             // Anywhere else it is damage.
                Session& s=sessions_[static_cast<std::size_t>(current_)];
                s.verdict=Verdict::Torn;s.reason="a line that is not a record";s.at=expected_;stopped_=true;
            }
            return;
        }
        if(r.kind=='o') {
            // The same open seen again is a replay from the very start of the session.
            if(current_>=0 && !done_ && r.session==sessions_[static_cast<std::size_t>(current_)].id && r.sequence==1) {
                if(!stopped_){if(text==accepted_[0])++sessions_[static_cast<std::size_t>(current_)].repeats;else reject("a repeat that differs");}
                return;
            }
            if(current_>=0 && !done_ && !stopped_)sessions_[static_cast<std::size_t>(current_)].verdict=Verdict::Unsealed;
            sessions_.push_back(Session{});current_=static_cast<int>(sessions_.size())-1;
            Session& s=sessions_.back();
            s.id=r.session;s.records=1;expected_=2;done_=false;stopped_=false;
            accepted_.clear();accepted_.push_back(text);
            if(r.sequence!=1)reject("open is not sequence 1");
            return;
        }
        if(current_<0 || r.session!=sessions_[static_cast<std::size_t>(current_)].id){++orphans_;return;}   // Never attached to a neighbour.
        if(stopped_)return;
        Session& s=sessions_[static_cast<std::size_t>(current_)];
        if(done_) {
            // After its close, the only thing a session can still be sent is a replay of itself.
            if(r.sequence<=accepted_.size() && text==accepted_[r.sequence-1])++s.repeats;else ++orphans_;
            return;
        }
        if(r.sequence<expected_) {
            if(text==accepted_[r.sequence-1])++s.repeats;        // The same record again, from a replay.
            else reject("a repeat that differs");
            return;
        }
        if(r.sequence>expected_){reject("gap");return;}
        accepted_.push_back(text);++expected_;++s.records;
        if(r.kind=='p') {
            ++s.passes;
            if(!balanced(r)){reject("unbalanced pass");return;}
            if((r.balanced==1)!=balanced(r)){reject("balanced flag disagrees with its counts");return;}
        } else {
            if(r.records!=s.records){reject("close count disagrees");return;}
            s.verdict=Verdict::Sealed;done_=true;
        }
    }
    std::vector<Session> sessions_;std::vector<std::string> accepted_;std::string partial_;
    int current_=-1;uint32_t expected_=0,orphans_=0,cutHeads_=0,cutTails_=0;
    bool firstLine_=true,done_=false,stopped_=false;
};
}
