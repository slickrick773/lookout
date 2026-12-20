#pragma once

#include "skateboard/core/chameleon.h"
#include <Arduino.h>
#include <atomic>
#include <cstring>
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"

namespace skateboard::platform::esp32c5 {

// The poll and GAP/GATT callbacks run on the existing NimBLE host queue.
// The product loop exchanges only the request and the status snapshot.
class ChameleonClient {
    using Query=core::chameleon::Query;
    using State=core::chameleon::State;
    using Status=core::chameleon::Status;
    static constexpr uint16_t noLink=0xffff;
public:
    static void start() {
        auto& s=session();
        ble_npl_callout_init(&s.poll,nimble_port_get_dflt_eventq(),poll,nullptr);
        schedule();
    }
    static void want(bool on) {session().wanted.store(on);}
    static Status status() {
        auto& s=session();
        portENTER_CRITICAL(&s.guard);
        const auto snapshot=s.snapshot;
        portEXIT_CRITICAL(&s.guard);
        return snapshot;
    }
    static void observe(const ble_gap_disc_desc& report) {
        auto& s=session();
        if(s.state!=State::Discovering)return;
        for(size_t at=0;at<report.length_data;) {
            const size_t length=report.data[at];
            if(!length || at+1+length>report.length_data)break;
            const auto type=report.data[at+1];
            const auto* value=report.data+at+2;
            constexpr char name[]="Chameleon";
            if((type==8 || type==9) && length>sizeof(name)-1 &&
               std::memcmp(value,name,sizeof(name)-1)==0) {
                if(s.candidate && ble_addr_cmp(&s.peer,&report.addr)!=0) {
                    publish(State::Multiple);
                    return;
                }
                if(!s.candidate){s.peer=report.addr;s.candidate=true;s.foundAt=millis();}
                return;
            }
            at+=length+1;
        }
    }
private:
    struct Session {
        std::atomic<bool> wanted{false};
        bool requested=false,candidate=false,pending=false,connecting=false,writeWithoutReply=false,awaitingReply=false;
        State state=State::Idle;
        Status snapshot{};
        core::chameleon::Info info{};
        core::chameleon::Reply reply;
        portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
        ble_npl_callout poll{};
        ble_addr_t peer{};
        uint16_t link=noLink,serviceStart=0,serviceEnd=0,write=0,notify=0,descEnd=0,cccd=0;
        uint32_t deadline=0,foundAt=0,connectedAt=0,nextReadAt=0;
        size_t query=0;
        uintptr_t attempt=0;
        bool retried=false;
    };
    static Session& session(){static Session s;return s;}
    static void publish(State state) {
        auto& s=session();s.state=state;
        portENTER_CRITICAL(&s.guard);
        s.snapshot={state,s.info};
        portEXIT_CRITICAL(&s.guard);
    }
    static void schedule() {
        ble_npl_callout_reset(&session().poll,ble_npl_time_ms_to_ticks32(50));
    }
    static const ble_uuid128_t& uuid(uint8_t part) {
        static const ble_uuid128_t service=BLE_UUID128_INIT(0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x01,0x00,0x40,0x6e);
        static const ble_uuid128_t write=BLE_UUID128_INIT(0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x02,0x00,0x40,0x6e);
        static const ble_uuid128_t notify=BLE_UUID128_INIT(0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x03,0x00,0x40,0x6e);
        return part==1?service:part==2?write:notify;
    }
    static void close() {
        auto& s=session();
        if(s.connecting) {
            ++s.attempt;  // A late completion belongs to the cancelled request.
            s.connecting=false;
            ble_gap_conn_cancel();
        }
        if(s.link!=noLink)ble_gap_terminate(s.link,BLE_ERR_REM_USER_CONN_TERM);
    }
    static void fail() {publish(State::Failed);close();}
    static void connectionFailed(uint32_t now) {
        auto& s=session();
        close();
        if(s.retried || !s.wanted.load()) {
            publish(State::ConnectFailed);
            return;
        }
        s.retried=true;
        s.candidate=false;
        s.deadline=now+12000;
        publish(State::Discovering);
    }
    static bool current(uint16_t link){const auto& s=session();return s.requested && s.link==link &&
        (s.state==State::Reading || s.state==State::Ready);}
    static void poll(ble_npl_event*) {
        auto& s=session();const auto now=millis();
        if(!ble_hs_synced()){schedule();return;}
        const bool want=s.wanted.load();
        if(want!=s.requested) {
            s.requested=want;
            s.info={};s.pending=false;s.awaitingReply=false;s.candidate=false;
            if(want){s.retried=false;s.deadline=now+12000;publish(State::Discovering);}
            else {publish(State::Idle);close();}
        }
        if(s.state==State::Discovering) {
            if(int32_t(now-s.deadline)>=0)publish(s.candidate || s.retried?State::ConnectFailed:State::NotFound);
            else if(s.candidate && now-s.foundAt>=350 && !ble_gap_disc_active() &&
                    !s.connecting && s.link==noLink) {
                uint8_t own=0;
                if(!ble_hs_id_infer_auto(0,&own) && !ble_gap_connect(own,&s.peer,4000,nullptr,event,reinterpret_cast<void*>(++s.attempt))) {
                    s.deadline=now+6000;
                    s.connecting=true;publish(State::Connecting);
                }
            }
        } else if(s.state==State::Connecting && int32_t(now-s.deadline)>=0) {
            connectionFailed(now);
        } else if(s.state==State::Reading || s.state==State::Ready) {
            if(s.state==State::Ready && s.query==core::chameleon::queries.size() &&
               int32_t(now-s.nextReadAt)>=0) {
                s.query=0;s.deadline=now+4000;
            }
            if(s.query<core::chameleon::queries.size() && int32_t(now-s.deadline)>=0)fail();
            else if(!s.pending && s.cccd && s.query<core::chameleon::queries.size() &&
                    (core::chameleon::queries[s.query]!=Query::Battery || now-s.connectedAt>=5000)) {
                const auto query=core::chameleon::queries[s.query];
                const auto frame=core::chameleon::request(query);
                s.reply.reset(query);
                s.pending=true;s.awaitingReply=true;s.deadline=now+4000;
                const int result=s.writeWithoutReply?
                    ble_gattc_write_no_rsp_flat(s.link,s.write,frame.data(),frame.size()):
                    ble_gattc_write_flat(s.link,s.write,frame.data(),frame.size(),written,nullptr);
                if(result)fail();
            }
        }
        schedule();
    }
    static int service(uint16_t link,const ble_gatt_error* error,const ble_gatt_svc* found,void*) {
        auto& s=session();if(!current(link))return 0;
        if(!error->status && found){s.serviceStart=found->start_handle;s.serviceEnd=found->end_handle;}
        else if(error->status!=BLE_HS_EDONE || !s.serviceStart ||
                ble_gattc_disc_all_chrs(link,s.serviceStart,s.serviceEnd,characteristic,nullptr))fail();
        return 0;
    }
    static int characteristic(uint16_t link,const ble_gatt_error* error,const ble_gatt_chr* found,void*) {
        auto& s=session();if(!current(link))return 0;
        if(!error->status && found) {
            if(s.notify && !s.descEnd && found->def_handle>s.notify)s.descEnd=found->def_handle-1;
            if(!ble_uuid_cmp(&found->uuid.u,&uuid(2).u) &&
               (found->properties & (BLE_GATT_CHR_PROP_WRITE_NO_RSP | BLE_GATT_CHR_PROP_WRITE))) {
                s.write=found->val_handle;
                s.writeWithoutReply=found->properties & BLE_GATT_CHR_PROP_WRITE_NO_RSP;
            }
            if(!ble_uuid_cmp(&found->uuid.u,&uuid(3).u) &&
               (found->properties & BLE_GATT_CHR_PROP_NOTIFY))s.notify=found->val_handle;
        } else if(error->status!=BLE_HS_EDONE || !s.write || !s.notify ||
                  ble_gattc_disc_all_dscs(link,s.notify,s.descEnd?s.descEnd:s.serviceEnd,descriptor,nullptr))fail();
        return 0;
    }
    static int descriptor(uint16_t link,const ble_gatt_error* error,uint16_t,const ble_gatt_dsc* found,void*) {
        auto& s=session();if(!current(link))return 0;
        static const ble_uuid16_t ccc=BLE_UUID16_INIT(0x2902);
        if(!error->status && found) {
            if(!ble_uuid_cmp(&found->uuid.u,&ccc.u))s.cccd=found->handle;
        } else {
            const uint8_t on[]={1,0};
            s.pending=true;
            if(error->status!=BLE_HS_EDONE || !s.cccd ||
               ble_gattc_write_flat(link,s.cccd,on,sizeof on,subscribed,nullptr))fail();
        }
        return 0;
    }
    static int written(uint16_t link,const ble_gatt_error* error,ble_gatt_attr*,void*) {
        if(current(link) && error->status)fail();
        return 0;
    }
    static int subscribed(uint16_t link,const ble_gatt_error* error,ble_gatt_attr*,void*) {
        if(current(link)) {
            if(error->status)fail();
            else session().pending=false;
        }
        return 0;
    }
    static int event(ble_gap_event* event,void* attempt) {
        auto& s=session();
        switch(event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if(reinterpret_cast<uintptr_t>(attempt)!=s.attempt) {
                if(!event->connect.status)ble_gap_terminate(event->connect.conn_handle,BLE_ERR_REM_USER_CONN_TERM);
                return 0;
            }
            s.connecting=false;
            if(event->connect.status){if(s.state==State::Connecting)connectionFailed(millis());return 0;}
            s.link=event->connect.conn_handle;
            if(!s.wanted.load() || s.state!=State::Connecting){close();return 0;}
            s.serviceStart=s.serviceEnd=s.write=s.notify=s.descEnd=s.cccd=0;
            s.query=0;s.pending=true;s.awaitingReply=false;s.connectedAt=millis();s.deadline=s.connectedAt+8000;
            publish(State::Reading);
            if(ble_gattc_disc_svc_by_uuid(s.link,&uuid(1).u,service,nullptr))fail();
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            if(event->disconnect.conn.conn_handle!=s.link)break;
            s.link=noLink;
            if(s.state==State::Ready || s.state==State::Reading) {
                s.info={};publish(State::Failed);
            }
            break;
        case BLE_GAP_EVENT_NOTIFY_RX: {
            const auto& rx=event->notify_rx;
            if(!current(rx.conn_handle) || rx.attr_handle!=s.notify || !s.awaitingReply || s.query>=core::chameleon::queries.size())break;
            uint8_t bytes[13];
            const size_t length=OS_MBUF_PKTLEN(rx.om);
            if(!length || length>sizeof bytes || os_mbuf_copydata(rx.om,0,length,bytes)){fail();break;}
            const auto result=s.reply.append(bytes,length,s.info);
            if(result==core::chameleon::Result::Invalid){fail();break;}
            if(result==core::chameleon::Result::Complete) {
                s.pending=false;s.awaitingReply=false;++s.query;s.deadline=millis()+8000;
                const bool complete=s.query==core::chameleon::queries.size();
                if(complete)s.nextReadAt=millis()+2000;
                publish(s.state==State::Ready || complete?State::Ready:State::Reading);
            }
            break;
        }
        default:break;
        }
        return 0;
    }
};

} // namespace skateboard::platform::esp32c5
