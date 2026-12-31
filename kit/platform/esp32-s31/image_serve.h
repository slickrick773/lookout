#pragma once
// A node's new image handed to it over a connection, one node at a time: what the board that gives nodes an
// image does once a node has joined its network (node_update_host.h raises that network; the C5's
// platform/esp32-c5/node_update_host.h is the same serving under Arduino). It answers one request with the
// image's size and its bytes and says no more, which is what a node checks: the first line a 200, exactly
// the bytes offered, and nothing after them (platform/esp32-c5/node_update.h, take).
//
// It knows nothing of what the image is or where it is kept: the product hands serve() a function that
// reads it. Nothing here is the chip's own. It is written to the sockets ESP-IDF and a desk both have, so
// the desk's test fetches from it as a node does.
//
// serve() waits, for a node to come and for each piece to go: never from a radio's receiver, nor from a
// task that draws.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
namespace skateboard::platform::esp32s31 {
class ImageServe {
public:
    // Up to `room` bytes of the image from `offset` into `out`. How many, or less than 1 if it cannot.
    using Read=int(*)(void* context,uint32_t offset,uint8_t* out,size_t room);
    enum class Served : uint8_t {Nobody,Whole,NotAsked,ReadFailed,Cut,Stopped};

    // A port listened on, on every address this board has. The socket, or less than 0.
    static int listenOn(uint16_t port) {
        const int listener=::socket(AF_INET,SOCK_STREAM,0);
        if(listener<0)return -1;
        const int yes=1;setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof yes);
        sockaddr_in here{};
        here.sin_family=AF_INET;here.sin_port=htons(port);here.sin_addr.s_addr=htonl(INADDR_ANY);
        if(::bind(listener,reinterpret_cast<const sockaddr*>(&here),sizeof here) || ::listen(listener,1)){::close(listener);return -1;}
        return listener;
    }
    static void stopListening(int listener) {if(listener>=0)::close(listener);}

    // Wait up to `waitMs` for a node to connect to `listener`, and serve it `size` bytes of the image through
    // `buffer`. `sent` counts them as they go, from nought at each connection. Nobody: no one came. Whole:
    // every byte was taken. `stop`, if given and set by another task, ends it between two pieces: Stopped.
    static Served serve(int listener,uint32_t size,Read read,void* context,uint8_t* buffer,size_t bufferBytes,std::atomic<uint32_t>& sent,uint32_t waitMs,
                        const std::atomic<bool>* stop=nullptr,uint32_t patienceSeconds=10) {
        if(listener<0 || !read || !buffer || !bufferBytes)return Served::Nobody;
        fd_set waiting;FD_ZERO(&waiting);FD_SET(listener,&waiting);
        timeval wait{};wait.tv_sec=static_cast<decltype(wait.tv_sec)>(waitMs/1000);wait.tv_usec=static_cast<decltype(wait.tv_usec)>((waitMs%1000)*1000);
        if(::select(listener+1,&waiting,nullptr,nullptr,&wait)<=0)return Served::Nobody;
        const int client=::accept(listener,nullptr,nullptr);
        if(client<0)return Served::Nobody;
        sent.store(0);
        patience(client,patienceSeconds,0);
        Served result=Served::NotAsked;
        if(asked(client,patienceSeconds,stop)) {
            char head[96];
            const int length=std::snprintf(head,sizeof head,"HTTP/1.0 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: %lu\r\n\r\n",static_cast<unsigned long>(size));
            result=sendAll(client,reinterpret_cast<const uint8_t*>(head),static_cast<size_t>(length))?Served::Whole:Served::Cut;
            for(uint32_t at=0;result==Served::Whole && at<size;) {
                if(stop && stop->load()){result=Served::Stopped;break;}
                const int n=read(context,at,buffer,std::min<size_t>(bufferBytes,size-at));
                if(n<=0){result=Served::ReadFailed;break;}
                if(!sendAll(client,buffer,static_cast<size_t>(n))){result=Served::Cut;break;}
                at+=static_cast<uint32_t>(n);sent.store(at);
            }
        }
        ::shutdown(client,SHUT_WR);                          // Nothing more: a node counts the bytes, and takes fewer for no image.
        // Let the node read to the end before the connection goes.
        if(result==Served::Whole){uint8_t rest;patience(client,2,0);const auto until=Clock::now()+std::chrono::seconds(5);while(ready(client,until,stop) && ::recv(client,&rest,1,0)>0){}}
        ::close(client);
        return result;
    }

private:
    static void patience(int socket,uint32_t seconds,uint32_t microseconds) {
        timeval t{};t.tv_sec=static_cast<decltype(t.tv_sec)>(seconds);t.tv_usec=static_cast<decltype(t.tv_usec)>(microseconds);
        setsockopt(socket,SOL_SOCKET,SO_SNDTIMEO,&t,sizeof t);setsockopt(socket,SOL_SOCKET,SO_RCVTIMEO,&t,sizeof t);
    }
    static bool sendAll(int socket,const uint8_t* bytes,size_t length) {
        while(length) {
            const auto n=::send(socket,bytes,length,0);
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
            if(tail==0x0D0A0D0Au)return !std::memcmp(first,"GET ",4);
        }
        return false;
    }
};
} // namespace skateboard::platform::esp32s31
