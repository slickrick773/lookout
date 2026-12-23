#pragma once
// Which way one device is, from its signal while the holder turns on the spot with the handheld
// held in front: the body shades what comes from behind. Pure: readings with the way faced go in,
// a direction and how far to trust it come out.
//
// The circle is kept as 24 sectors of 15 degrees, each the fading mean of its own readings. One
// turn of a cosine is laid over them by least squares, so the dip behind counts as much as the
// peak ahead and no one strong reading decides. How well the curve fits says how far off the
// direction may be; with too little of the circle, too little rise and fall, or too loose a fit
// there is none. A strong network that falls silent one way round is taken as weak that way.
//
// That a whole-curve fit beats the strongest reading, and that silence is a reading, is how
// 0ct0's SGT. WARHOG (github.com/0ct0sec/SGTWARHOG, MIT) does its Vision; this code is our own.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace lookout {
class Direction {
public:
    static constexpr std::size_t sectors=24;
    static constexpr float sectorDegrees=360.0f/sectors;
    // Heard round the circle: in `needSectors` of its parts at least, with no stretch of more than `gapMost` parts
    // together unheard. (It was 14 parts anywhere. A network the radio comes round to every two seconds is heard
    // in every other part of a quick turn, all the way round, and that says as much as 14 in a row; half a turn
    // still says nothing. Seen on a handheld, 2026-12-18: 49 devices of 290 stopped at 8 to 13 parts.)
    static constexpr int needSectors=10,gapMost=4,needSwingDb=4;
    static constexpr float showWithin=22,keepWithin=30;  // Degrees, one standard error.
    static constexpr uint32_t halfLifeMs=20000,goneMs=60000,silentMs=600,stillMs=3000;
    // RADAR's devices keep a turn's readings longer, and a part heard once counts for half, not a third. FIND
    // follows one thing as the holder walks, and what it heard a place ago must go quickly; RADAR places many
    // from one turn on the spot, a network is heard about once in each part, and with a 20 s half-life the start
    // of a 50 s turn was all but gone by its end. By made-up turns (a reading every 2.4 s, 3 dB of fading): one
    // turn of 50 s placed 6 in 100 before and 94 after, all within 30 degrees, and with nothing to find 1 or 2
    // in 1000 either way.
    static constexpr uint32_t lastingHalfLifeMs=45000,lastingGoneMs=100000;
    void lasting(bool yes) {lasting_=yes;}
    static constexpr float stillDegrees=20,stillDb=6;
    struct Result {
        bool known=false;
        int toward=-1;                                  // 0 to 359 clockwise, in the turn's own count.
        int within=180,swingDb=0,covered=0;             // `covered` sectors of 24 have readings.
        int gap=int(sectors);                           // The longest stretch of sectors together without one.
        bool round=false;                               // Heard round the circle: enough to look for a direction.
    };

    void clear() {*this=Direction{};}
    void add(float degrees,int8_t dbm,uint32_t ms) {
        if(dbm>=0 || dbm<-120)return;
        put(degrees,dbm,ms);
        weakest_=std::min<int>(weakest_,dbm);
        pace_=heard_?std::min<float>(20.0f,pace_*0.95f+0.05f*1000.0f/std::max<uint32_t>(50,ms-heardMs_)):0;
        // Its rhythm: the listening time between one reading and the next, as it usually is.
        if(heard_){const float gap=static_cast<float>(std::min<uint32_t>(3000,quietMs_));gapMs_=readings_>1?gapMs_*0.9f+gap*0.1f:gap;}
        heard_=true;heardMs_=ms;silentAt_=ms;++readings_;quietMs_=0;
    }
    // Call often with the way faced now: something heard several times a second that stops being
    // heard is hidden from here, not gone, and that is worth as much as a weak reading.
    // Silence is five of its usual gaps with nothing, and never less than `silentMs`: a network heard twice a
    // second is not silent at 600 ms (seen on a handheld, 2026-12-18: the gaps were written down and the mark sat a
    // quarter turn off).
    // `listening` is false while the radio was away and could not have heard it (Wi-Fi's turn, for a
    // Bluetooth device): only time spent listening counts as silence, or every such turn would be
    // written down as a weak reading (seen on a handheld, 2026-12-17: gaps of 2 to 3 s at the PARKED pace, now LINGER).
    void silence(float degrees,uint32_t ms,bool listening=true) {
        const uint32_t step=std::min<uint32_t>(300,ms-tickMs_);tickMs_=ms;
        hold(degrees,ms,step);
        if(listening)quietMs_+=step;
        if(!heard_ || readings_<30 || pace_<3 || !listening || static_cast<float>(quietMs_)<std::max<float>(silentMs,5*gapMs_) || ms-heardMs_<silentMs || ms-heardMs_>15000 || ms-silentAt_<250)return;
        silentAt_=ms;++silences_;put(degrees,static_cast<float>(std::max(-100,weakest_-2)),ms);
    }
    uint32_t readings() const {return readings_;}
    uint32_t silences() const {return silences_;}        // For the bench line: how many weak readings silence wrote.
    // The mean level of a sector, or 0 with nothing heard in it of late.
    float level(std::size_t sector,uint32_t ms) const {return weight(sector,ms)>0?mean_[sector]:0;}

    const Result& solve(uint32_t ms) {
        result_.covered=0;
        // The sums of the three unknowns: level = m + a cos(way) + b sin(way).
        double n=0,c=0,s=0,cc=0,cs=0,ss=0,y=0,yc=0,ys=0;
        std::array<float,sectors> w{};
        for(std::size_t i=0;i<sectors;++i) {
            w[i]=weight(i,ms);if(w[i]<=0)continue;
            ++result_.covered;
            const double k=w[i],co=ways().cosine[i],si=ways().sine[i],v=mean_[i];
            n+=k;c+=k*co;s+=k*si;cc+=k*co*co;cs+=k*co*si;ss+=k*si*si;y+=k*v;yc+=k*v*co;ys+=k*v*si;
        }
        const bool was=result_.known;result_.known=false;
        int gap=0,run=0;
        for(std::size_t i=0;i<2*sectors && result_.covered;++i){if(w[i%sectors]>0)run=0;else gap=std::max(gap,++run);}
        result_.gap=result_.covered?std::min(gap,static_cast<int>(sectors)):static_cast<int>(sectors);
        result_.round=result_.covered>=needSectors && result_.gap<=gapMost;
        if(!result_.round)return result_;
        // Take the level out, which leaves two unknowns.
        const double A=cc-c*c/n,B=cs-c*s/n,D=ss-s*s/n,p=yc-y*c/n,q=ys-y*s/n,det=A*D-B*B;
        if(det<1e-3)return result_;
        const double a=(p*D-q*B)/det,b=(q*A-p*B)/det,m=(y-a*c-b*s)/n,size=std::hypot(a,b);
        double left=0;
        for(std::size_t i=0;i<sectors;++i)if(w[i]>0){const double off=mean_[i]-(m+a*ways().cosine[i]+b*ways().sine[i]);left+=w[i]*off*off;}
        const double spread=std::max(1.0,left/std::max(1.0,n-3));
        result_.swingDb=static_cast<int>(std::lround(2*size));
        if(size<0.5)return result_;
        fit_={static_cast<float>(m),static_cast<float>(a),static_cast<float>(b)};fitted_=true;
        // The error of (a, b) across the direction it points, as an angle.
        const double u=-b/size,v=a/size,across=spread*(u*u*D-2*u*v*B+v*v*A)/det;
        result_.within=static_cast<int>(std::min(180.0,std::sqrt(std::max(0.0,across))/size*57.2958));
        int toward=static_cast<int>(std::lround(std::atan2(b,a)*57.2958));if(toward<0)toward+=360;
        result_.toward=toward%360;
        result_.known=result_.swingDb>=needSwingDb && result_.within<=(was?keepWithin:showWithin);
        return result_;
    }
    const Result& result() const {return result_;}
    // Something at `toward`, seen from the way faced now: 0 ahead, 90 to the right.
    static int from(float facing,int toward) {
        const float off=std::fmod(static_cast<float>(toward)-facing,360.0f);
        return static_cast<int>(std::lround(off<0?off+360.0f:off))%360;
    }
    static std::size_t sectorAt(float degrees) {
        float d=std::fmod(degrees,360.0f);if(d<0)d+=360.0f;
        return std::min<std::size_t>(sectors-1,static_cast<std::size_t>(d/sectorDegrees));
    }
private:
    static double middle(std::size_t i) {return (static_cast<double>(i)+0.5)*sectorDegrees/57.29577951;}
    // The cosine and sine of each sector's middle, worked out once: the board has no float unit, and RADAR
    // solves one of these for every device it hears, every second.
    struct Ways {std::array<double,sectors> cosine{},sine{};};
    static const Ways& ways() {
        static const Ways made=[]{Ways w;for(std::size_t i=0;i<sectors;++i){w.cosine[i]=std::cos(middle(i));w.sine[i]=std::sin(middle(i));}return w;}();
        return made;
    }
    uint32_t gone() const {return lasting_?lastingGoneMs:goneMs;}
    float weight(std::size_t i,uint32_t ms) const {
        const uint32_t age=ms-at_[i];
        if(!count_[i] || age>=gone())return 0;
        return std::min(1.0f,count_[i]/(lasting_?2.0f:3.0f))*std::exp2(-static_cast<float>(age)/static_cast<float>(lasting_?lastingHalfLifeMs:halfLifeMs));
    }
    // Standing still, facing one way, with what is heard there still as the fit says: nothing has
    // changed, so the readings from the turn do not age, and the mark stays for as long as one
    // stands (before, a minute of standing lost it). A turn, or a level that has moved by more than
    // `stillDb`, and they age again.
    void hold(float degrees,uint32_t ms,uint32_t step) {
        if(std::fabs(degrees-anchor_)>stillDegrees){anchor_=degrees;anchorMs_=ms;}
        if(!result_.known || !fitted_ || ms-anchorMs_<stillMs)return;
        const std::size_t i=sectorAt(degrees);
        if(!count_[i] || ms-at_[i]>=4000)return;                       // Not heard here of late: no telling.
        const float said=fit_[0]+fit_[1]*static_cast<float>(ways().cosine[i])+fit_[2]*static_cast<float>(ways().sine[i]);
        if(std::fabs(mean_[i]-said)>stillDb)return;
        for(std::size_t k=0;k<sectors;++k)if(count_[k] && k!=i)at_[k]+=step;
    }
    void put(float degrees,float dbm,uint32_t ms) {
        const std::size_t i=sectorAt(degrees);
        if(count_[i] && ms-at_[i]>=4000)count_[i]*=0.5f;       // Back here after a while: the new visit leads.
        if(ms-at_[i]>=gone())count_[i]=0;
        count_[i]=std::min(12.0f,count_[i]+1);
        mean_[i]+=(dbm-mean_[i])/count_[i];
        at_[i]=ms;
    }
    std::array<float,sectors> mean_{},count_{};std::array<uint32_t,sectors> at_{};
    Result result_{};
    uint32_t heardMs_=0,silentAt_=0,readings_=0,silences_=0;int weakest_=0;float pace_=0;bool heard_=false;
    uint32_t tickMs_=0,quietMs_=0,anchorMs_=0;float anchor_=0,gapMs_=0;std::array<float,3> fit_{};bool fitted_=false,lasting_=false;
};
}
