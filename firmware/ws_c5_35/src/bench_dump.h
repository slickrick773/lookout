// Bench code, kept out of the product's file. Included by main.cpp at one place, only when
// its build flag is given, and written against main.cpp's own statics.
// -DLOOKOUT_DEVICE_LOG_DUMP. Inside namespace matchlog.
// Print every match file on the card to the serial port, whole, then carry on: for reading
// a drive's log without taking the card out. The lines carry addresses and names, so this is
// for a bench build and a private machine. Nothing is written or removed.
// With -DLOOKOUT_DEVICE_WARDRIVE_CHECK: the newest wardriving file is read and checked on the
// board, and only counts go to the serial port. The file says where the board was; none of its
// rows, and no place, is printed. (A mode that printed the file was here for one day and was
// removed at the owner's say.)
[[maybe_unused]] static void checkWardrive() {
    delay(8000);                                                 // Time for a listener to attach.
    SPI.begin(WsC5_35::LCD_SCLK,WsC5_35::LCD_MISO,WsC5_35::LCD_MOSI);
    if(!SD.begin(WsC5_35::SD_CS,SPI,cardHz)){Serial.println("WCHECK,no_card");SD.end();return;}
    char name[40];int newest=-1;
    // The files are numbered from 000 with no gaps, so the first name missing ends the search:
    // asking the card about all thousand names took half a minute.
    for(int n=0;n<maxFiles;++n){std::snprintf(name,sizeof name,"/lookout_wardrive_%03d.csv",n);if(SD.exists(name))newest=n;else break;}
    if(newest<0){Serial.println("WCHECK,no_file");SD.end();return;}
    std::snprintf(name,sizeof name,"/lookout_wardrive_%03d.csv",newest);
    File file=SD.open(name,FILE_READ);
    if(!file){Serial.println("WCHECK,cannot_open");SD.end();return;}
    static const char names[]="MAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,CurrentLongitude,AltitudeMeters,AccuracyMeters,RCOIs,MfgrId,Type";
    const unsigned bytes=static_cast<unsigned>(file.size());
    char line[256];size_t length=0;bool tooLong=false;
    unsigned lines=0,rows=0,wifi=0,ble=0,badFields=0,badMac=0,badTime=0,badPlace=0,badFrequency=0,badType=0,overlong=0;
    bool versionLine=false,namesLine=false,endsWithNewline=false;
    // How the Wi-Fi rows divide: on the meeting channel (heard by this board) or elsewhere (with
    // NODES on, only a node can have heard those); and how many rows each network got. Counted
    // by a number made from each address; no address is kept or printed.
    unsigned wifiMeeting=0,wifiElsewhere=0,distinct=0,mostRows=0,tableFull=0;
    struct Seen {uint32_t key;uint32_t rows;};
    constexpr size_t slots=4096;
    Seen* seen=static_cast<Seen*>(heap_caps_calloc(slots,sizeof(Seen),MALLOC_CAP_SPIRAM));
    auto digits=[](const char* s,size_t from,size_t count){for(size_t i=0;i<count;++i)if(s[from+i]<'0' || s[from+i]>'9')return false;return true;};
    auto check=[&]() {
        ++lines;
        if(tooLong){++overlong;return;}
        if(lines==1){versionLine=!strncmp(line,"WigleWifi-1.6,",14);return;}
        if(lines==2){namesLine=!strcmp(line,names);return;}
        ++rows;
        char* field[14];size_t count=0;field[count++]=line;
        for(char* c=line;*c;++c)if(*c==','){*c=0;if(count<14)field[count++]=c+1;else {count=15;break;}}
        if(count!=14){++badFields;return;}
        const char* m=field[0];bool mac=strlen(m)==17;
        for(size_t i=0;mac && i<17;++i)mac=i%3==2?m[i]==':':((m[i]>='0' && m[i]<='9') || (m[i]>='a' && m[i]<='f'));
        badMac+=!mac;
        const char* t=field[3];
        badTime+=!(strlen(t)==19 && digits(t,0,4) && t[4]=='-' && digits(t,5,2) && t[7]=='-' && digits(t,8,2) && t[10]==' ' &&
                   digits(t,11,2) && t[13]==':' && digits(t,14,2) && t[16]==':' && digits(t,17,2) && t[0]=='2' && t[1]=='0');
        // A place that is a number and not nought, nought: no more is looked at, and nothing of it is printed.
        const double latitude=atof(field[7]),longitude=atof(field[8]);
        badPlace+=!(strchr(field[7],'.') && strchr(field[8],'.') && latitude>=-90 && latitude<=90 && longitude>=-180 && longitude<=180 && !(latitude==0 && longitude==0));
        const bool isWifi=!strcmp(field[13],"WIFI"),isBle=!strcmp(field[13],"BLE") || !strcmp(field[13],"BT");
        wifi+=isWifi;ble+=isBle;badType+=!isWifi && !isBle;
        if(isWifi) {
            ++(atoi(field[4])==1?wifiMeeting:wifiElsewhere);
            uint32_t key=2166136261u;for(const char* c=m;*c;++c)key=(key^static_cast<uint8_t>(*c))*16777619u;
            if(!key)key=1;
            if(seen) {
                size_t at=key%slots,tried=0;
                while(seen[at].key && seen[at].key!=key && tried<slots){at=(at+1)%slots;++tried;}
                if(tried==slots)++tableFull;
                else {if(!seen[at].key){seen[at].key=key;++distinct;}if(++seen[at].rows>mostRows)mostRows=seen[at].rows;}
            }
        }
        if(isWifi)badFrequency+=static_cast<unsigned>(atoi(field[5]))!=skateboard::core::wigle::frequencyMhz(static_cast<unsigned>(atoi(field[4]))) || !atoi(field[5]);
        if(isBle)badFrequency+=strcmp(field[4],"0") || strcmp(field[5],"0") || strcmp(field[2],"Misc [LE]");
    };
    while(file.available()) {
        const int c=file.read();
        endsWithNewline=c=='\n';
        if(c=='\n'){line[length]=0;check();length=0;tooLong=false;}
        else if(length<sizeof line-1)line[length++]=static_cast<char>(c);
        else tooLong=true;
    }
    if(length){line[length]=0;check();}
    file.close();
    Serial.printf("WCHECK,file=%03d,bytes=%u,lines=%u,version_line=%d,names_line=%d,ends_with_newline=%d\n",newest,bytes,lines,versionLine,namesLine,endsWithNewline);
    Serial.printf("WCHECK,rows=%u,wifi=%u,ble=%u,bad_field_count=%u,bad_address=%u,bad_time=%u,bad_place=%u,bad_frequency=%u,bad_type=%u,overlong=%u\n",
                  rows,wifi,ble,badFields,badMac,badTime,badPlace,badFrequency,badType,overlong);
    Serial.printf("WCHECK,wifi_meeting_channel=%u,wifi_other_channels=%u,wifi_networks=%u,most_rows_for_one=%u,count_table_full=%u\n",
                  wifiMeeting,wifiElsewhere,distinct,mostRows,tableFull);
    heap_caps_free(seen);
    Serial.println("WCHECK,done");
    SD.end();
}
static void dump() {
    delay(8000);                                                 // Time for a listener to attach.
    SPI.begin(WsC5_35::LCD_SCLK,WsC5_35::LCD_MISO,WsC5_35::LCD_MOSI);
    if(!SD.begin(WsC5_35::SD_CS,SPI,cardHz)){Serial.println("DUMP,no_card");SD.end();return;}
    char name[40];unsigned files=0;
    for(int n=0;n<maxFiles;++n) {
        std::snprintf(name,sizeof name,"/skateboard_matches_%03d.csv",n);
        if(!SD.exists(name))continue;
        File file=SD.open(name,FILE_READ);
        if(!file)continue;
        ++files;
        Serial.printf("DUMP,file,%s,bytes=%u\n",name,static_cast<unsigned>(file.size()));
        char line[160];size_t length=0;
        while(file.available()) {
            const int c=file.read();
            if(c=='\n' || length==sizeof line-1){line[length]=0;Serial.printf("DUMP,%03d,%s\n",n,line);length=0;delay(2);if(c!='\n')line[length++]=static_cast<char>(c);}
            else if(c>=32)line[length++]=static_cast<char>(c);
        }
        if(length){line[length]=0;Serial.printf("DUMP,%03d,%s\n",n,line);}
        file.close();
    }
    Serial.printf("DUMP,done,files=%u\n",files);
    unsigned journals=0;
    for(int n=0;n<maxFiles;++n) {
        std::snprintf(name,sizeof name,"/lookout_journal_%03d.txt",n);
        if(!SD.exists(name))continue;
        File file=SD.open(name,FILE_READ);
        if(!file)continue;
        ++journals;
        Serial.printf("JDUMP,file,%03d,bytes=%u\n",n,static_cast<unsigned>(file.size()));
        // Whole lines as they are, and a last line with no end marked as such: the reader cares.
        char line[200];size_t length=0;
        while(file.available()) {
            const int c=file.read();
            if(c=='\n'){line[length]=0;Serial.printf("JDUMP,%03d,L,%s\n",n,line);length=0;delay(2);}
            else if(length<sizeof line-1)line[length++]=static_cast<char>(c);
        }
        if(length){line[length]=0;Serial.printf("JDUMP,%03d,P,%s\n",n,line);}
        file.close();
    }
    Serial.printf("JDUMP,done,files=%u\n",journals);
    SD.end();
}
