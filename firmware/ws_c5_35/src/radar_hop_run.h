// RADAR's quick listening while the holder turns: the radio side of src/radar_hop.h. Included by
// radar_run.h, after it.
//
// A task of its own. While RADAR is open and the gyro says the holder is turning, it borrows the radio
// between two of the Wi-Fi scan's channels (Skateboard's radio_guest.h, as SPECTRUM does), puts it on the
// next one or two of the channels networks have been heard on, listens there for one beacon's length, and
// puts it back where the scans left it. What the listener hears meanwhile comes here and nowhere else, and
// goes to RADAR as any other reading does. Nothing is sent. The scans, the recording and the nodes carry on
// in the rests between, hearing less until the turn is over; with RADAR shut, or the holder still, nothing
// here runs.
//
// Serial: HOP every 5 s while RADAR is open.
namespace radarlive::hop {
namespace rh=lookout::radarhop;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static rh::Channels* channels=nullptr;                    // In the large memory.
static TaskHandle_t handle=nullptr;
static std::atomic<bool> wanted{false};
static std::atomic<uint32_t> turns{0},refused{0},stays{0},notSet{0},notBack{0},turnSumMs{0},worstMs{0},frames{0};
static uint8_t going[rh::Channels::most]{};static std::atomic<uint8_t> goingCount{0};   // For the serial line only.

// On the Wi-Fi task: a network was heard on its own channel.
static void heardOn(uint8_t channel) {
    if(!channels)return;
    portENTER_CRITICAL(&lock);channels->heard(channel,millis());portEXIT_CRITICAL(&lock);
}
// On the Wi-Fi task, for each frame heard during one of this file's turns.
static void heardFrame(void* buffer,int type) {
    frames.fetch_add(1,std::memory_order_relaxed);
    ::radarlive::wifiFrame(static_cast<const wifi_promiscuous_pkt_t*>(buffer),static_cast<wifi_promiscuous_pkt_type_t>(type));
}
static void task(void*) {
    auto& guest=c5::RadioGuest::shared();
    bool was=false;std::size_t at=0;uint32_t faded=millis();
    for(;;) {
        const bool go=wanted.load();
        if(go!=was){guest.open(go);was=go;}
        if(!go){ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(200));continue;}
        static rh::Channels copy;                          // Sorted out of the lock: the listener is not kept waiting.
        portENTER_CRITICAL(&lock);
        if(millis()-faded>=30000){faded=millis();channels->fade();}
        copy=*channels;
        portEXIT_CRITICAL(&lock);
        uint8_t list[rh::Channels::most];
        const std::size_t n=copy.pick(list,millis());
        for(std::size_t i=0;i<n;++i)going[i]=list[i];
        goingCount.store(static_cast<uint8_t>(n));
        if(!n){vTaskDelay(pdMS_TO_TICKS(200));continue;}
        const rh::Plan plan=rh::plan(nodes::on);
        if(!guest.begin(c5::RadioTurns::shared(),1500,[]{vTaskDelay(1);})){refused.fetch_add(1);vTaskDelay(pdMS_TO_TICKS(20));continue;}
        const uint32_t from=millis();
        uint8_t home=0;wifi_second_chan_t second=WIFI_SECOND_CHAN_NONE;esp_wifi_get_channel(&home,&second);
        guest.hear(heardFrame);
        for(uint8_t k=0;k<plan.channels && wanted.load();++k) {
            const uint8_t channel=list[at++%n];
            if(esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)!=ESP_OK){notSet.fetch_add(1);continue;}
            stays.fetch_add(1);
            vTaskDelay(pdMS_TO_TICKS(plan.stayMs));
        }
        guest.hear(nullptr);
        if(esp_wifi_set_channel(home?home:1,WIFI_SECOND_CHAN_NONE)!=ESP_OK)notBack.fetch_add(1);
        const uint32_t took=millis()-from;
        guest.end(took);
        turns.fetch_add(1);turnSumMs.fetch_add(took);
        if(took>worstMs.load())worstMs.store(took);
        vTaskDelay(pdMS_TO_TICKS(plan.restMs));            // The scans' turn, and Bluetooth's.
    }
}
// Once, with Wi-Fi up.
static void begin() {
    void* room=heap_caps_aligned_alloc(8,sizeof(rh::Channels),MALLOC_CAP_SPIRAM);
    if(!room){Serial.println("HOP,ready=0");return;}
    channels=new(room) rh::Channels;
    const bool made=xTaskCreateWithCaps(task,"radarhop",4096,nullptr,1,&handle,MALLOC_CAP_SPIRAM)==pdPASS;
    if(!made)handle=nullptr;
    Serial.printf("HOP,ready=%d\n",made);
}
// Every pass of the run loop: RADAR open, the holder turning, and SPECTRUM not at the radio.
static void step(bool open) {
    if(!handle)return;
#ifdef LOOKOUT_HOP_FORCE
    const bool turningNow=true;                            // For a bench with nobody to turn the board.
#else
    const bool turningNow=turning::moving.turning(millis());
#endif
    const bool go=open && turningNow && !spectrumlive::wanted.load();
    if(go!=wanted.load()){wanted.store(go);if(go)xTaskNotifyGive(handle);}
}
static void told() {
    char list[rh::Channels::most*4+1]{};std::size_t used=0;
    for(uint8_t i=0;i<goingCount.load() && used+5<sizeof list;++i)used+=static_cast<std::size_t>(std::snprintf(list+used,sizeof list-used,i?"/%u":"%u",going[i]));
    const uint32_t n=turns.exchange(0),sum=turnSumMs.exchange(0);
    auto& guest=c5::RadioGuest::shared();
    Serial.printf("HOP,on=%d,turning=%d,turns=%lu,refused=%lu,stays=%lu,frames=%lu,turn_ms=%lu,worst_ms=%lu,not_set=%lu,not_back=%lu,scan_late=%lu,ble_late=%lu,nodes=%d,channels=%s\n",
        wanted.load(),turning::moving.turning(millis()),static_cast<unsigned long>(n),static_cast<unsigned long>(refused.exchange(0)),static_cast<unsigned long>(stays.exchange(0)),
        static_cast<unsigned long>(frames.exchange(0)),static_cast<unsigned long>(n?sum/n:0),static_cast<unsigned long>(worstMs.exchange(0)),static_cast<unsigned long>(notSet.load()),
        static_cast<unsigned long>(notBack.load()),static_cast<unsigned long>(guest.late()),static_cast<unsigned long>(c5::RadioTurns::shared().late()),nodes::on?1:0,list);
}
}
