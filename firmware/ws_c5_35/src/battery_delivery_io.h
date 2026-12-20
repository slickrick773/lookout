// Included inside nodes. The radio task takes guard when feeding observations.
// The UI task alone reads serial and persists atomic NVS blobs outside guard.
static batterybench::Capture batteryCapture;
static Preferences batteryPrefs;
static bool batteryOk=false;
static uint32_t checkpointAt=0;
static void saveBattery(const batterybench::Record& record) {
    batteryOk=batteryOk && batteryPrefs.putBytes("capture",&record,sizeof record)==sizeof record;
}
static void batteryBegin() {
    batteryOk=batteryPrefs.begin("delivery-v1",false);
    auto& r=batteryCapture.r;
    if(batteryOk && batteryPrefs.isKey("capture"))
        batteryOk=batteryPrefs.getBytesLength("capture")==sizeof r &&
            batteryPrefs.getBytes("capture",&r,sizeof r)==sizeof r && r.version==1 && r.status<=batterybench::Unobserved;
    if(batteryOk && batteryCapture.reboot())saveBattery(r);
}
static bool batteryNumber(const char* s,uint32_t& number) {
    number=0;
    while(*s) {
        const unsigned digit=unsigned(*s++-'0');
        if(digit>9 || number>(UINT32_MAX-digit)/10)return false;
        number=number*10+digit;
    }
    return number!=0;
}
static void batteryCommand(char* line) {
    uint32_t id=0;uint8_t scanner[3]{};
    bool arm=false;
    if(!strncmp(line,"ARM,",4)) {
        char* sep=strchr(line+4,',');
        if(sep && strlen(sep+1)==6) {
            *sep=0;arm=batteryNumber(line+4,id);
            for(unsigned i=0;i<6;++i) {
                const char c=sep[i+1];
                const int digit=c>='0'&&c<='9'?c-'0':c>='A'&&c<='F'?c-'A'+10:c>='a'&&c<='f'?c-'a'+10:-1;
                if(digit<0){arm=false;break;}
                scanner[i/2]=uint8_t(scanner[i/2]*16+digit);
            }
        }
    }
    const bool start=!strncmp(line,"START,",6) && batteryNumber(line+6,id);
    const bool end=!strncmp(line,"END,",4) && batteryNumber(line+4,id);
    bool changed=false,ok=false;
    portENTER_CRITICAL(&guard);
    if(batteryOk) {
        if(arm)changed=batteryCapture.arm(id,scanner);
        else if(start && on)changed=batteryCapture.start(id,millis());
        else if(end && id==batteryCapture.r.id)changed=batteryCapture.finish();
        ok=changed || !strcmp(line,"READ");
    }
    const auto r=batteryCapture.r;
    portEXIT_CRITICAL(&guard);
    if(changed){saveBattery(r);checkpointAt=millis();}
    Serial.printf("HD1,%u,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%u\n",unsigned(ok && batteryOk),
        (unsigned long)r.id,(unsigned long)r.status,(unsigned long)r.masks[0],(unsigned long)r.masks[1],
        (unsigned long)r.reports,(unsigned long)r.firstMs,(unsigned long)r.lastMs,unsigned(on));
}
static void pollBattery() {
    const uint32_t now=millis();
    portENTER_CRITICAL(&guard);
    const bool activeRun=batteryCapture.r.status==batterybench::Active;
    const bool expired=activeRun && now-batteryCapture.startMs>=batterybench::duration;
    if(expired)batteryCapture.finish();
    const bool save=activeRun && (expired || now-checkpointAt>=5000);
    const auto r=batteryCapture.r;
    portEXIT_CRITICAL(&guard);
    if(save){saveBattery(r);checkpointAt=now;}
    static char line[40];static size_t used=0;
    for(unsigned budget=0;budget<64 && Serial.available();++budget) {
        const int c=Serial.read();
        if(c=='\r')continue;
        if(c=='\n') {
            if(used<sizeof line){line[used]=0;batteryCommand(line);}
            used=0;
        } else if(c<32 || c>126)used=sizeof line;
        else if(used<sizeof line)line[used++]=char(c);
    }
}
