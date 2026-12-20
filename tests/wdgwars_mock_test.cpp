// One recording sent to the mock WDG Wars server in wdgwars_mock_test.py, over plain TCP to this
// computer only (127.0.0.1 is the one address it knows). The request, where the rows end and what
// the answer means are src/upload_plan.h, as on the board; the bytes go in the board's order and
// in pieces of its size (exchange() in firmware/ws_c5_35/src/upload_run.h).
//
//   wdgwars-mock-test PORT KEYS_FILE RECORDING
//
// Prints the status, the verdict, the body's length and whether a mark would be made; never the key.
#include "upload_plan.h"
#include <algorithm>
#include <arpa/inet.h>
#include <csignal>
#include <fstream>
#include <iterator>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
using namespace lookout::upload;

static std::string whole(const char* path) {
    std::ifstream in(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}
static bool writeAll(int to,const char* at,std::size_t length) {
    while(length) {
        const ssize_t n=::send(to,at,length,0);
        if(n<=0)return false;
        at+=n;length-=static_cast<std::size_t>(n);
    }
    return true;
}
static bool writeFile(int to,const std::string& file,uint32_t begin,uint32_t end) {
    for(uint32_t at=begin;at<end;) {
        const uint32_t n=std::min<uint32_t>(16384,end-at);
        if(!writeAll(to,file.data()+at,n))return false;
        at+=n;
    }
    return true;
}

int main(int argc,char** argv) {
    if(argc!=4)return 2;
    std::signal(SIGPIPE,SIG_IGN);
    const std::string keyText=whole(argv[2]),file=whole(argv[3]);
    Keys keys;parseKeys(keyText.data(),keyText.size(),keys);
    const auto size=static_cast<uint32_t>(file.size());
    if(due(Service::WdgWars,keys,{size,false,0},Marks{})!=Due::Yes)return 3;
    // The opening lines and the last whole row, from the file's two ends, as sendOne() finds them.
    const uint32_t edge=std::min(edgeBytes,size);
    const auto* bytes=reinterpret_cast<const uint8_t*>(file.data());
    const uint32_t header=headerEnd(bytes,edge),end=lastRowEnd(bytes+size-edge,edge,size-edge);
    if(!header || end<=header)return 4;
    Request r=wdgwarsRequest(keys,"lookout_wardrive_007.csv",end);
    if(!r.ok())return 5;

    int status=0;std::string answer;
    const int to=::socket(AF_INET,SOCK_STREAM,0);
    sockaddr_in where{};where.sin_family=AF_INET;where.sin_port=htons(static_cast<uint16_t>(std::atoi(argv[1])));
    where.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    if(!::connect(to,reinterpret_cast<const sockaddr*>(&where),sizeof where)) {
        bool sent=writeAll(to,r.head,r.headBytes);
        r.wipe();
        sent=sent && writeAll(to,r.before,r.beforeBytes) && writeFile(to,file,0,header) && writeFile(to,file,header,end) &&
             writeAll(to,r.after,r.afterBytes);
        if(sent) {
            char piece[2048];ssize_t n;
            while(answer.size()<2047 && (n=::recv(to,piece,2047-answer.size(),0))>0)answer.append(piece,static_cast<std::size_t>(n));
            if(!answer.compare(0,7,"HTTP/1.") && answer.size()>12)status=std::atoi(answer.c_str()+9);
        }
    }
    ::close(to);
    const auto blank=answer.find("\r\n\r\n");
    const std::string body=blank==std::string::npos?"":answer.substr(blank+4,1023);
    static constexpr const char* words[]={"sent","refused","again","later","stop"};
    const Verdict verdict=judge(Service::WdgWars,status,body.c_str());
    char mark[64]="";
    if(verdict==Verdict::Sent || verdict==Verdict::Refused)
        markLine(mark,sizeof mark,Service::WdgWars,size,1,1,verdict==Verdict::Sent?Outcome::Sent:Outcome::Refused,status);
    std::printf("http=%d verdict=%s bytes=%lu mark=%s",status,words[static_cast<int>(verdict)],static_cast<unsigned long>(end),mark[0]?mark:"none\n");
}
