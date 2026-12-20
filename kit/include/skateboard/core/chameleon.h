#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace skateboard::core::chameleon {

// RRG ChameleonUltra protocol: only the four read-only device queries.
enum class Query : uint16_t { Firmware=1000, Mode=1002, Slot=1018, Battery=1025 };
inline constexpr std::array<Query,4> queries{Query::Firmware,Query::Mode,Query::Slot,Query::Battery};

inline uint8_t check(const uint8_t* bytes,std::size_t count) {
    uint8_t sum=0;
    for(std::size_t i=0;i<count;++i)sum+=bytes[i];
    return static_cast<uint8_t>(0-sum);
}

inline std::array<uint8_t,10> request(Query query) {
    const auto id=static_cast<uint16_t>(query);
    std::array<uint8_t,10> frame{0x11,0xef,uint8_t(id>>8),uint8_t(id),0,0,0,0,0,0};
    frame[8]=check(frame.data()+2,6);
    return frame;
}

struct Info {
    uint16_t firmware=0xffff;
    int8_t battery=-1, mode=-1, slot=-1;
};

enum class Result { More, Complete, Invalid };

class Reply {
public:
    void reset(Query query) { query_=query; used_=0; }
    Result append(const uint8_t* bytes,std::size_t count,Info& info) {
        if(count>frame_.size()-used_)return Result::Invalid;
        for(std::size_t i=0;i<count;++i)frame_[used_++]=bytes[i];
        if((used_ && frame_[0]!=0x11) || (used_>=2 && frame_[1]!=0xef))return Result::Invalid;
        if(used_<9)return Result::More;
        if(read16(2)!=static_cast<uint16_t>(query_) || read16(4)!=0x68 ||
           check(frame_.data()+2,7)!=0)return Result::Invalid;
        const std::size_t expected=query_==Query::Battery?3:query_==Query::Firmware?2:1;
        if(read16(6)!=expected || used_>expected+10)return Result::Invalid;
        if(used_<expected+10)return Result::More;
        if(check(frame_.data()+9,expected+1)!=0)return Result::Invalid;
        switch(query_) {
        case Query::Firmware: info.firmware=read16(9);break;
        case Query::Mode:
            if(frame_[9]>1)return Result::Invalid;
            info.mode=static_cast<int8_t>(frame_[9]);break;
        case Query::Slot:
            if(frame_[9]>7)return Result::Invalid;
            info.slot=static_cast<int8_t>(frame_[9]+1);break;
        case Query::Battery:
            if(!read16(9) || frame_[11]>100)return Result::Invalid;
            info.battery=static_cast<int8_t>(frame_[11]);break;
        }
        return Result::Complete;
    }
private:
    uint16_t read16(std::size_t at) const {return uint16_t(frame_[at]<<8|frame_[at+1]);}
    std::array<uint8_t,13> frame_{};
    std::size_t used_=0;
    Query query_=Query::Firmware;
};

enum class State : uint8_t { Idle, TurnOffBridge, Discovering, Connecting, Reading, Ready, NotFound, Multiple, Failed, ConnectFailed };
struct Status { State state=State::Idle; Info info{}; };

} // namespace skateboard::core::chameleon
