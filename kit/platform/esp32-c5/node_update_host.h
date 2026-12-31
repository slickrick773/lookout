#pragma once
// Platform, ESP32-C5 under the Arduino framework: the handheld's side of a node update
// (core/node_link.h, Update; platform/esp32-c5/node_update.h for the node's). It is an access
// point on the node link's meeting channel, so that the link goes on working while a node is
// joined, and it serves an image to one node at a time on a port of its own address.
//
// It knows nothing of what the image is or where it is kept: the product hands serve() a
// function that reads the image, and says in the Update frame what the node should expect.
// The network's name and passphrase are the product's to make, new for each run.
//
// begin() and end() reach the Wi-Fi library's settings: call them from a task whose stack is
// in internal memory. serve() waits, and may be called from any task.
#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <chrono>
#include <esp_wifi.h>
#include <lwip/sockets.h>
#include "wifi_ram.h"
namespace skateboard::platform::esp32c5 {
class NodeUpdateHost {
public:
    // Up to `room` bytes of the image from `offset` into `out`. How many, or less than 1 if it cannot.
    using Read=int(*)(void* context,uint32_t offset,uint8_t* out,size_t room);
    enum class Served : uint8_t {Nobody,Whole,NotAsked,ReadFailed,Cut};

    // The access point and the listening port. False if either would not start. The station
    // side stays up beside it: the node link speaks through that.
    static bool begin(const char* network,const char* passphrase,uint8_t channel,uint16_t port) {
        end();
        if(!wifiInMemory())return false;       // The access point's passphrase stays in memory (wifi_ram.h).
        if(!WiFi.mode(WIFI_AP_STA) || !WiFi.softAP(network,passphrase,channel,0,2))return false;
        esp_wifi_set_ps(WIFI_PS_NONE);
        listener()=::socket(AF_INET,SOCK_STREAM,0);
        if(listener()<0)return false;
        const int yes=1;setsockopt(listener(),SOL_SOCKET,SO_REUSEADDR,&yes,sizeof yes);
        sockaddr_in here{};
        here.sin_family=AF_INET;here.sin_port=htons(port);here.sin_addr.s_addr=htonl(INADDR_ANY);
        if(::bind(listener(),reinterpret_cast<const sockaddr*>(&here),sizeof here) || ::listen(listener(),1)){end();return false;}
        return true;
    }
    static void end() {
        if(listener()>=0){::close(listener());listener()=-1;}
        if(WiFi.getMode()&WIFI_AP)WiFi.softAPdisconnect(true);
    }
    static bool up() {return listener()>=0;}
    static unsigned joined() {return WiFi.softAPgetStationNum();}

    // Wait up to `waitMs` for a node to connect, and serve it `size` bytes of the image through
    // `buffer`. `sent` counts them as they go, from nought at each connection. Nobody: no one
    // came. Whole: every byte was taken.
    static Served serve(uint32_t size,Read read,void* context,uint8_t* buffer,size_t bufferBytes,std::atomic<uint32_t>& sent,uint32_t waitMs) {
        if(listener()<0)return Served::Nobody;
        fd_set waiting;FD_ZERO(&waiting);FD_SET(listener(),&waiting);
        timeval wait{static_cast<long>(waitMs/1000),static_cast<long>(waitMs%1000)*1000};
        if(::select(listener()+1,&waiting,nullptr,nullptr,&wait)<=0)return Served::Nobody;
        const int client=::accept(listener(),nullptr,nullptr);
        if(client<0)return Served::Nobody;
        sent.store(0);
        const timeval patience{10,0};
        setsockopt(client,SOL_SOCKET,SO_SNDTIMEO,&patience,sizeof patience);setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,&patience,sizeof patience);
        Served result=Served::NotAsked;
        if(asked(client,10,nullptr)) {
            char head[96];
            const int length=snprintf(head,sizeof head,"HTTP/1.0 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: %lu\r\n\r\n",static_cast<unsigned long>(size));
            result=sendAll(client,reinterpret_cast<const uint8_t*>(head),static_cast<size_t>(length))?Served::Whole:Served::Cut;
            for(uint32_t at=0;result==Served::Whole && at<size;) {
                const int n=read(context,at,buffer,std::min<uint32_t>(bufferBytes,size-at));
                if(n<=0){result=Served::ReadFailed;break;}
                if(!sendAll(client,buffer,static_cast<size_t>(n))){result=Served::Cut;break;}
                at+=static_cast<uint32_t>(n);sent.store(at);
            }
        }
        ::shutdown(client,SHUT_WR);
        // Let the node read to the end before the connection goes.
        if(result==Served::Whole){uint8_t rest;const timeval brief{2,0};setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,&brief,sizeof brief);const auto until=Clock::now()+std::chrono::seconds(5);while(ready(client,until,nullptr) && ::recv(client,&rest,1,0)>0){}}
        ::close(client);
        return result;
    }

private:
    static int& listener() {static int socket=-1;return socket;}
    static bool sendAll(int socket,const uint8_t* bytes,size_t length) {
        while(length) {
            const int n=::send(socket,bytes,length,0);
            if(n<=0)return false;
            bytes+=n;length-=static_cast<size_t>(n);
        }
        return true;
    }
    // Whether a byte is there to read before `until`; not if `stop` is set meanwhile. A reader that waits a while for each byte
    // can be held for hours by somebody who sends one now and then, so the whole of it has a limit.
    using Clock=std::chrono::steady_clock;
    static bool ready(int socket,Clock::time_point until,const std::atomic<bool>* stop) {
        while(!(stop && stop->load()) && Clock::now()<until) {
            fd_set waiting;FD_ZERO(&waiting);FD_SET(socket,&waiting);
            timeval slice{};slice.tv_usec=200000;
            const int n=::select(socket+1,&waiting,nullptr,nullptr,&slice);
            if(n)return n>0;
        }
        return false;
    }
    // The request's opening lines up to the empty line: true if it asks for something with GET, all of it within `seconds`.
    static bool asked(int socket,uint32_t seconds,const std::atomic<bool>* stop) {
        const auto until=Clock::now()+std::chrono::seconds(seconds);
        char first[4]{};size_t got=0;uint32_t tail=0;
        for(size_t n=0;n<1024;++n) {
            char c;
            if(!ready(socket,until,stop) || ::recv(socket,&c,1,0)!=1)return false;
            if(got<sizeof first)first[got++]=c;
            tail=tail<<8|static_cast<uint8_t>(c);
            if(tail==0x0D0A0D0Au)return !memcmp(first,"GET ",4);
        }
        return false;
    }
};
} // namespace skateboard::platform::esp32c5
