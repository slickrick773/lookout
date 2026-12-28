#pragma once
// Core: where the receiver says it is, from the bytes it sends. A product reads its GPS
// however its board allows and hands every byte here with the time it arrived; this runs
// the strict parser (lc76g_nmea.h) and keeps the latest answer. It is told which receiver the
// board carries: the LC76G unless it says otherwise.
//
// It says there is a fix only while the receiver keeps saying so: a position older than
// `staleMs` is no longer one. It knows no serial port, no board and no clock but the times
// it is given. One task feeds it and reads it; a product that reads from another task takes
// its own copy.
#include "skateboard/core/gps/lc76g_nmea.h"
namespace skateboard::gps {

struct Position {
    bool heard = false;          // The receiver has sent at least one sentence this parser reads.
    bool fix = false;            // A position, reported within `staleMs`.
    double latitude = 0, longitude = 0;   // Decimal degrees; meaningful only with a fix.
    uint8_t satellites = 0;      // Used in the solution, from the last GGA. Zero when not reported.
    uint8_t inView = 0;          // Seen in the sky, fix or not: the GSV totals of every system heard within `staleMs`.
    float hdop = 0;              // Zero when not reported.
    uint32_t ageMs = 0;          // Since the position was reported; meaningful only with a fix.
    float altitudeM = 0;         // Above mean sea level, from the last GGA that gave one; zero when not reported.
    // How fast and which way over the ground, from the last RMC that carried a position. Each only with a
    // fix and only if that sentence gave it: a receiver standing still often gives no course.
    bool speedSaid = false, courseSaid = false;
    float speedMps = 0, courseDegrees = 0;   // Metres a second; degrees from true north, under 360.
    // The receiver's date and time (UTC), from its last RMC that carried both, within `staleMs`.
    bool dated = false;
    uint16_t year = 0; uint8_t month = 0, day = 0, hour = 0, minute = 0, second = 0;
};

class PositionTracker {
public:
    static constexpr uint32_t staleMs = 5000;
    explicit PositionTracker(Policy policy = Policy{true, 2020, 2099, LeapPolicy::PreserveWithoutUnix},
                             Receiver receiver = Receiver::Lc76g) : parser_(policy, receiver) {}

    // Every byte, in the order received, with the time it arrived.
    void push(char byte, uint32_t nowMs) {
        // The parser wants receive times that never go back; many bytes share a millisecond
        // and the millisecond clock wraps, so each byte's time is at least one past the last.
        const uint64_t at = static_cast<uint64_t>(nowMs) * 1000u;
        stamp_ = at > stamp_ ? at : stamp_ + 1;
        // The start of each sentence is kept, for the one kind read here that the parser leaves.
        if (byte == '$') headSize_ = 0;
        if (headSize_ < sizeof head_ - 1) { head_[headSize_++] = byte; head_[headSize_] = 0; }
        Sentence s;
        if (!parser_.push(byte, stamp_, s)) return;
        if (s.outcome == Outcome::Unsupported) {   // A sentence the parser does not read: not an error. Its checksum has passed.
            ++unsupported_;
            view(nowMs);
            return;
        }
        if (s.outcome != Outcome::Parsed) { ++malformed_; return; }
        ++parsed_;
        heard_ = true;
        if (s.kind == Kind::Gga) {
            satellites_ = s.gga.satellites_used.present() ? static_cast<uint8_t>(s.gga.satellites_used.value > 255 ? 255 : s.gga.satellites_used.value) : 0;
            hdop_ = s.gga.hdop_dimensionless.present() ? static_cast<float>(s.gga.hdop_dimensionless.value) : 0;
            if (s.gga.altitude_msl_m.present()) altitude_ = static_cast<float>(s.gga.altitude_msl_m.value);
        }
        if (s.kind == Kind::Rmc && s.epoch.present() && s.rmc.date.present() && s.rmc.date.value.year.present()) {
            const Date& d = s.rmc.date.value; const TimeOfDay& at = s.epoch.value;
            year_ = static_cast<uint16_t>(d.year.value); month_ = static_cast<uint8_t>(d.month); day_ = static_cast<uint8_t>(d.day);
            hour_ = static_cast<uint8_t>(at.hour); minute_ = static_cast<uint8_t>(at.minute); second_ = static_cast<uint8_t>(at.second > 59 ? 59 : at.second);
            datedAtMs_ = nowMs; dated_ = true;
        }
        if (s.kind != Kind::Rmc && s.kind != Kind::Gga) return;
        if (s.gnss_position_reported()) {
            latitude_ = s.latitude_degrees.value; longitude_ = s.longitude_degrees.value;
            fixAtMs_ = nowMs; fixed_ = true; ++fixes_;
            if (s.kind == Kind::Rmc) {               // The one sentence that says them: a GGA between two leaves them be.
                speedSaid_ = s.rmc.speed_knots.present(); courseSaid_ = s.rmc.course_degrees.present();
                speed_ = speedSaid_ ? static_cast<float>(s.rmc.speed_knots.value * metresASecondAKnot) : 0;
                course_ = courseSaid_ ? static_cast<float>(s.rmc.course_degrees.value) : 0;
            }
        } else if (s.solution == Solution::NoFix) { fixed_ = false; speedSaid_ = courseSaid_ = false; }   // The receiver says it has none.
    }
    Position now(uint32_t nowMs) const {
        Position p;
        p.heard = heard_;
        p.fix = fixed_ && nowMs - fixAtMs_ < staleMs;
        if (p.fix) { p.latitude = latitude_; p.longitude = longitude_; p.ageMs = nowMs - fixAtMs_; }
        if (p.fix && speedSaid_) { p.speedSaid = true; p.speedMps = speed_; }
        if (p.fix && courseSaid_) { p.courseSaid = true; p.courseDegrees = course_; }
        p.satellites = satellites_; p.hdop = hdop_; p.altitudeM = altitude_;
        p.dated = dated_ && nowMs - datedAtMs_ < staleMs;
        if (p.dated) { p.year = year_; p.month = month_; p.day = day_; p.hour = hour_; p.minute = minute_; p.second = second_; }
        unsigned seen = 0;
        for (const View& v : views_) if (v.talker[0] && nowMs - v.atMs < staleMs) seen += v.count;
        p.inView = static_cast<uint8_t>(seen > 255 ? 255 : seen);
        return p;
    }
    // Sentences read, sentences of a kind this does not read, and sentences that were wrong.
    uint32_t parsed() const { return parsed_; }
    uint32_t unsupported() const { return unsupported_; }
    uint32_t malformed() const { return malformed_; }
    uint32_t fixes() const { return fixes_; }       // Sentences that carried a position.

private:
    // "$xxGSV,total messages,this message,satellites in view,...": each system (GP, GL, GA, GB,
    // GQ, and BD from an ATGM336H) reports its own total, in every message of its group.
    void view(uint32_t nowMs) {
        if (headSize_ < 12 || head_[0] != '$' || head_[3] != 'G' || head_[4] != 'S' || head_[5] != 'V' || head_[6] != ',') return;
        unsigned field = 0, value = 0; bool digits = false;
        for (std::size_t i = 7; i < headSize_; ++i) {
            const char c = head_[i];
            if (c >= '0' && c <= '9') { value = value * 10 + static_cast<unsigned>(c - '0'); digits = true; continue; }
            if (c != ',' && c != '*') return;
            if (field == 2) {
                if (!digits || value > 99) return;
                View* slot = nullptr;
                for (View& v : views_) if (v.talker[0] == head_[1] && v.talker[1] == head_[2]) slot = &v;
                if (!slot) for (View& v : views_) if (!v.talker[0] || nowMs - v.atMs >= staleMs) { slot = &v; break; }
                if (slot) { slot->talker[0] = head_[1]; slot->talker[1] = head_[2]; slot->count = static_cast<uint8_t>(value); slot->atMs = nowMs; }
                return;
            }
            ++field; value = 0; digits = false;
        }
    }
    struct View { char talker[2]{}; uint8_t count = 0; uint32_t atMs = 0; };
    View views_[6]{};
    char head_[24]{}; std::size_t headSize_ = 0;
    Parser parser_;
    bool heard_ = false, fixed_ = false;
    double latitude_ = 0, longitude_ = 0;
    uint8_t satellites_ = 0; float hdop_ = 0, altitude_ = 0;
    static constexpr double metresASecondAKnot = 1852.0 / 3600.0;
    bool speedSaid_ = false, courseSaid_ = false; float speed_ = 0, course_ = 0;
    bool dated_ = false; uint16_t year_ = 0; uint8_t month_ = 0, day_ = 0, hour_ = 0, minute_ = 0, second_ = 0; uint32_t datedAtMs_ = 0;
    uint32_t fixAtMs_ = 0, parsed_ = 0, unsupported_ = 0, malformed_ = 0, fixes_ = 0;
    uint64_t stamp_ = 0;
};

} // namespace skateboard::gps
