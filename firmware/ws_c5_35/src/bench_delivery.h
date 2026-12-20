// Synthetic overlapping-6-9-v1 delivery witness. Access under the node lock.
#pragma once
#include <cstdint>
#include <cstring>

struct BenchDelivery {
    uint32_t masks[2]{};
    uint8_t sender[3]{};
    bool armed=false,started=false,automatic=false;

    struct Reporter {
        uint8_t id[3]{};
        uint32_t at=0;
        bool used=false;
    };
    Reporter reporters[4]{};

    void reported(unsigned slot,const uint8_t* node,uint32_t now) {
        auto& r=reporters[slot];
        std::memcpy(r.id,node,3);r.at=now;r.used=true;
        if(armed && automatic && std::memcmp(sender,node,3)) {
            armed=false;started=false; // Invalidate even if the second scanner later disappears.
        }
    }
    bool armSole(uint32_t now,uint32_t freshMs) {
        if(armed)return false;
        started=false;
        const Reporter* only=nullptr;
        for(const auto& r:reporters) {
            if(!r.used || now-r.at>=freshMs)continue;
            if(only)return false;
            only=&r;
        }
        if(!only)return false;
        std::memcpy(sender,only->id,3);
        masks[0]=masks[1]=0;automatic=true;started=true;armed=true;return true;
    }

    // A + six hex digits selects one scanner. R reads. S freezes for later reads.
    bool command(const char* line) {
        if(!std::strcmp(line,"R"))return started;
        if(!std::strcmp(line,"S")){armed=false;return started;}
        if(line[0]!='A' || std::strlen(line)!=7)return false;
        uint32_t id=0;
        for(unsigned i=1;i<7;++i) {
            const char c=line[i];
            if(c>='0' && c<='9')id=id*16+c-'0';
            else if(c>='A' && c<='F')id=id*16+c-'A'+10;
            else if(c>='a' && c<='f')id=id*16+c-'a'+10;
            else return false;
        }
        sender[0]=id>>16;sender[1]=id>>8;sender[2]=id;
        masks[0]=masks[1]=0;automatic=false;started=true;armed=true;return true;
    }
    void observe(const uint8_t* node,uint8_t channel,const uint8_t* addr) {
        if(!armed || std::memcmp(sender,node,3) || (channel!=6 && channel!=9))return;
        const unsigned band=channel==9;
        if(addr[0]==2 && !addr[1] && !addr[2] && addr[3]==0x41+band &&
           !addr[4] && addr[5]<20)masks[band]|=uint32_t{1}<<addr[5];
    }
};
