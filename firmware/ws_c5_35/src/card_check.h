// Bench code, kept out of the product's file: the [env:lookout_card_check] build only (LOOKOUT_CARD_CHECK, the
// number of one drive). Once, some seconds after the start, in the card's own task:
//  - CARDCHECK,drive lines: each drive's size and what its marks say of each service;
//  - the drive named by the flag is marked sent to WDG Wars, if the other two are marked and it is not: a build
//    from before a 202 counted as sent left it so, and SEND ALL would send it a second time;
//  - CARDCHECK,axon: how many lines of the alert logs say BODY CAM or AXON, and of how many things, by whether
//    the address is in Axon's own block.
// Counts and drive numbers only: no name, no address, no place.
namespace cardcheck {
namespace up=lookout::upload;
static up::Marks marksAt(const char* path,uint32_t size) {
    static char text[2048];
    File f=SD.open(path);if(!f)return {};
    if(f.size()>sizeof text)f.seek(f.size()-sizeof text);
    const int n=f.read(reinterpret_cast<uint8_t*>(text),sizeof text);f.close();
    return n>0?up::parseMarks(text,static_cast<size_t>(n),size):up::Marks{};
}
static void drives() {
    matchlog::cardlist::visitFiles([](const FILINFO& folder) {
        const int n=lookout::folders::driveNumber(folder.fname);
        if(!(folder.fattrib&AM_DIR) || n<0)return;
        char rows[112],marks[112];const int id=n+lookout::folders::firstFolderId;
        lookout::folders::recordingPath(rows,sizeof rows,id,false);lookout::folders::recordingPath(marks,sizeof marks,id,false,true);
        FILINFO file{};if(f_stat(rows,&file)!=FR_OK)return;
        const uint32_t size=static_cast<uint32_t>(file.fsize);
        up::Marks m=marksAt(marks,size);bool wrote=false;
        if(n==LOOKOUT_CARD_CHECK && m.sent(up::Service::Wardrift,size) && m.sent(up::Service::Wigle,size) && !m.sent(up::Service::WdgWars,size)) {
            char line[64];const size_t length=up::markLine(line,sizeof line,up::Service::WdgWars,size,1,1,up::Outcome::Sent);
            File f=SD.open(marks,FILE_APPEND);
            if(f){wrote=length && f.write(reinterpret_cast<const uint8_t*>(line),length)==length;f.flush();f.close();}
            m=marksAt(marks,size);
        }
        Serial.printf("CARDCHECK,drive=%d,bytes=%lu,wardrift=%d,wigle=%d,wdgwars=%d,marked_now=%d\n",n,static_cast<unsigned long>(size),
                      m.sent(up::Service::Wardrift,size),m.sent(up::Service::Wigle,size),m.sent(up::Service::WdgWars,size),wrote);
    },lookout::folders::drives,true);
}
struct Seen {uint8_t address[256][6];unsigned count;};
static bool add(Seen& s,const uint8_t* a) {
    for(unsigned i=0;i<s.count;++i)if(!memcmp(s.address[i],a,6))return false;
    if(s.count<256)memcpy(s.address[s.count++],a,6);
    return true;
}
static void axon() {
    static Seen own,other;own.count=other.count=0;
    unsigned files=0,total=0,ownLines=0,otherLines=0,random=0,alerts=0;int loudest=-128;
    for(const char* dir:{"/","/Lookout/Logs/Alerts"})matchlog::cardlist::visitFiles([&](const FILINFO& entry) {
        if(strncmp(entry.fname,"skateboard_matches_",19))return;
        char path[112];if(!lookout::folders::join(path,sizeof path,dir,entry.fname))return;
        File f=SD.open(path);if(!f)return;
        ++files;static char buffer[4096];char line[160];size_t used=0;int n;
        while((n=f.read(reinterpret_cast<uint8_t*>(buffer),sizeof buffer))>0)for(int i=0;i<n;++i) {
            if(buffer[i]!='\n'){if(used<sizeof line-1)line[used++]=buffer[i];continue;}
            line[used]=0;used=0;++total;
            // ms,radio,list,tier,address,name,channel_or_maker,dbm,...
            char* part[8];unsigned parts=0;for(char* c=line;parts<8;){part[parts++]=c;c=strchr(c,',');if(!c)break;*c++=0;}
            if(parts<8 || (strcmp(part[2],"BODY CAM") && strcmp(part[2],"AXON")))continue;
            unsigned b[6];if(sscanf(part[4],"%x:%x:%x:%x:%x:%x",b,b+1,b+2,b+3,b+4,b+5)!=6)continue;
            uint8_t a[6];for(int k=0;k<6;++k)a[k]=static_cast<uint8_t>(b[k]);
            if(a[0]==0 && a[1]==0x25 && a[2]==0xDF){++ownLines;add(own,a);}
            else {++otherLines;if(add(other,a) && (a[0]&2))++random;alerts+=!strcmp(part[3],"ALERT");loudest=std::max(loudest,atoi(part[7]));
                  Serial.printf("CARDCHECK,other,radio=%s,tier=%s,maker=%s,named=%d,dbm=%s\n",part[1],part[3],part[6],part[5][0]!=0,part[7]);}
        }
        f.close();
    },dir);
    Serial.printf("CARDCHECK,axon,files=%u,lines=%u,own_block_lines=%u,own_block_things=%u,other_lines=%u,other_things=%u,other_made_up_address=%u,other_alerts=%u,other_loudest=%d\n",
                  files,total,ownLines,own.count,otherLines,other.count,random,alerts,loudest);
}
static void service() {
    static bool did=false;
    if(did || !matchlog::cardMounted || millis()<20000)return;
    did=true;drives();axon();Serial.println("CARDCHECK,done");
}
}
