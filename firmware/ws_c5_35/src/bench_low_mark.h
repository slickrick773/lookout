// Bench code, kept out of the product's file. Included by main.cpp at one place, only when
// its build flag is given.
// -DLOOKOUT_LOW_MARK_BENCH: when internal memory is at its tightest, and what was arriving then.
//
// A task samples the free internal memory every millisecond (its stack is outside internal
// memory, so it does not take what it measures). Every ten seconds, and at once when the
// chip's own lowest mark has moved, one line: the least it saw in that span, what the node
// link's callback, the listener's callback and loop() each saw at their least, how many frames
// each took, the most node frames in any 100 ms, and how many node and listener frames arrived
// in the 16 ms before the least. Counts only.
// Who asks for internal memory while it is tight. The linker hands every allocation to the
// wrappers at the foot of this file (see the env's --wrap flags); below a floor each one is
// counted against the task that asked and the place it asked from.
#include <esp_memory_utils.h>
#include <cstdarg>
namespace lowwho {
#ifndef LOOKOUT_LOW_MARK_FLOOR
#define LOOKOUT_LOW_MARK_FLOOR 19000
#endif
static constexpr uint32_t floorBytes=LOOKOUT_LOW_MARK_FLOOR;   // -DLOOKOUT_LOW_MARK_FLOOR=10500 keeps only the deepest: the table holds 32 places.
struct Entry {void* from;TaskHandle_t task;uint32_t calls,bytes,biggest,least;bool isr;};
static Entry table[32];static uint32_t missed=0;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static inline void note(void* got,size_t size,void* from) {
    if(!got || !esp_ptr_internal(got))return;
    const uint32_t free=heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    if(free>=floorBytes)return;
    const bool isr=xPortInIsrContext();
    const TaskHandle_t task=isr?nullptr:xTaskGetCurrentTaskHandle();
    portENTER_CRITICAL_SAFE(&guard);
    Entry* e=nullptr;
    for(auto& t:table){if(t.calls && t.from==from && t.task==task && t.isr==isr){e=&t;break;}}
    if(!e)for(auto& t:table){if(!t.calls){e=&t;t.from=from;t.task=task;t.isr=isr;t.bytes=t.biggest=0;t.least=UINT32_MAX;break;}}
    if(e){++e->calls;e->bytes+=size;if(size>e->biggest)e->biggest=size;if(free<e->least)e->least=free;} else ++missed;
    portEXIT_CRITICAL_SAFE(&guard);
}
// In loop(), every ten seconds: what was counted, then forgotten.
static void tell() {
    static Entry copy[32];uint32_t over;
    portENTER_CRITICAL(&guard);
    memcpy(copy,table,sizeof copy);over=missed;missed=0;for(auto& t:table)t.calls=0;
    portEXIT_CRITICAL(&guard);
    for(const auto& t:copy)if(t.calls)
        Serial.printf("LOWWHO,task=%s,from=0x%08lx,calls=%lu,bytes=%lu,biggest=%lu,least=%lu\n",t.isr?"isr":(t.task?pcTaskGetName(t.task):"none"),
            static_cast<unsigned long>(reinterpret_cast<uintptr_t>(t.from)),static_cast<unsigned long>(t.calls),static_cast<unsigned long>(t.bytes),
            static_cast<unsigned long>(t.biggest),static_cast<unsigned long>(t.least));
    if(over)Serial.printf("LOWWHO,no_room=%lu\n",static_cast<unsigned long>(over));
}
}
extern "C" {
void* __real_malloc(size_t);void* __real_calloc(size_t,size_t);void* __real_realloc(void*,size_t);
void* __real_heap_caps_malloc(size_t,uint32_t);void* __real_heap_caps_calloc(size_t,size_t,uint32_t);void* __real_heap_caps_realloc(void*,size_t,uint32_t);
void* __wrap_malloc(size_t n){void* p=__real_malloc(n);lowwho::note(p,n,__builtin_return_address(0));return p;}
void* __wrap_calloc(size_t a,size_t b){void* p=__real_calloc(a,b);lowwho::note(p,a*b,__builtin_return_address(0));return p;}
void* __wrap_realloc(void* was,size_t n){void* p=__real_realloc(was,n);lowwho::note(p,n,__builtin_return_address(0));return p;}
void* __wrap_heap_caps_malloc(size_t n,uint32_t caps){void* p=__real_heap_caps_malloc(n,caps);lowwho::note(p,n,__builtin_return_address(0));return p;}
void* __wrap_heap_caps_calloc(size_t a,size_t b,uint32_t caps){void* p=__real_heap_caps_calloc(a,b,caps);lowwho::note(p,a*b,__builtin_return_address(0));return p;}
void* __wrap_heap_caps_realloc(void* was,size_t n,uint32_t caps){void* p=__real_heap_caps_realloc(was,n,caps);lowwho::note(p,n,__builtin_return_address(0));return p;}
// The aligned kind (what drivers ask for when memory must suit DMA) and the kind that takes a
// list of preferences in turn. The second is done here as the heap does it, one try for each.
void* __real_heap_caps_aligned_alloc(size_t,size_t,uint32_t);void* __real_heap_caps_aligned_calloc(size_t,size_t,size_t,uint32_t);
void* __wrap_heap_caps_aligned_alloc(size_t align,size_t n,uint32_t caps){void* p=__real_heap_caps_aligned_alloc(align,n,caps);lowwho::note(p,n,__builtin_return_address(0));return p;}
void* __wrap_heap_caps_aligned_calloc(size_t align,size_t a,size_t b,uint32_t caps){void* p=__real_heap_caps_aligned_calloc(align,a,b,caps);lowwho::note(p,a*b,__builtin_return_address(0));return p;}
void* __wrap_heap_caps_malloc_prefer(size_t n,size_t tries,...){va_list each;va_start(each,tries);void* p=nullptr;while(tries-- && !p)p=__real_heap_caps_malloc(n,va_arg(each,uint32_t));va_end(each);lowwho::note(p,n,__builtin_return_address(0));return p;}
void* __wrap_heap_caps_calloc_prefer(size_t a,size_t b,size_t tries,...){va_list each;va_start(each,tries);void* p=nullptr;while(tries-- && !p)p=__real_heap_caps_calloc(a,b,va_arg(each,uint32_t));va_end(each);lowwho::note(p,a*b,__builtin_return_address(0));return p;}
}
// Allocations the chip refused: the heap calls this for each. Counts only, and the last one's
// size, kind and asker. PSRAM's are counted apart.
namespace lowfail {
static std::atomic<uint32_t> internal{0},other{0},biggest{0},lastSize{0},lastCaps{0};static std::atomic<const char*> lastFrom{""};
static void refused(size_t size,uint32_t caps,const char* from) {
    if(caps&MALLOC_CAP_SPIRAM){other.fetch_add(1,std::memory_order_relaxed);return;}
    internal.fetch_add(1,std::memory_order_relaxed);lastSize.store(size,std::memory_order_relaxed);lastCaps.store(caps,std::memory_order_relaxed);lastFrom.store(from?from:"",std::memory_order_relaxed);
    uint32_t was=biggest.load(std::memory_order_relaxed);while(size>was && !biggest.compare_exchange_weak(was,size,std::memory_order_relaxed)){}
}
static void tell() {
    Serial.printf("LOWFAIL,internal=%lu,psram=%lu,biggest=%lu,last_size=%lu,last_caps=0x%lx,last_from=%s\n",static_cast<unsigned long>(internal.load()),static_cast<unsigned long>(other.load()),
        static_cast<unsigned long>(biggest.load()),static_cast<unsigned long>(lastSize.load()),static_cast<unsigned long>(lastCaps.load()),lastFrom.load());
}
}
// Internal memory fit for DMA, which is what the radios ask for: the main region and no other
// that has room. Sampled each millisecond beside the rest.
namespace lowdma {
static std::atomic<uint32_t> least{UINT32_MAX},sum{0},count{0};
static inline uint32_t now(){return heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA);}
static inline void sample() {
    const uint32_t free=now();sum.fetch_add(free,std::memory_order_relaxed);count.fetch_add(1,std::memory_order_relaxed);
    uint32_t was=least.load(std::memory_order_relaxed);while(free<was && !least.compare_exchange_weak(was,free,std::memory_order_relaxed)){}
}
static void tell() {
    const uint32_t n=count.exchange(0),total=sum.exchange(0),low=least.exchange(UINT32_MAX);
    Serial.printf("LOWDMA,free=%lu,least=%lu,mean=%lu,samples=%lu,largest=%lu\n",static_cast<unsigned long>(now()),static_cast<unsigned long>(low==UINT32_MAX?0:low),
        static_cast<unsigned long>(n?total/n:0),static_cast<unsigned long>(n),static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA)));
}
// What one file's opening took: told by the writer that opened it.
static inline void opened(unsigned slot,unsigned buffer,bool set,uint32_t before) {
    Serial.printf("LOWOPEN,slot=%u,buffer=%u,set=%d,dma_before=%lu,dma_after=%lu\n",slot,buffer,set,static_cast<unsigned long>(before),static_cast<unsigned long>(now()));
}
}
namespace lowmark {
enum Where : uint8_t {NodeFrame,Listener,Loop,Sampler,wheres};
static std::atomic<uint32_t> least[wheres],calls[wheres];
static std::atomic<uint32_t> spanAt{0},span{0},mostSpan{0};
static std::atomic<uint32_t> nodeFramesBefore{0},listenerFramesBefore{0},nodeFramesAll{0},listenerFramesAll{0};
static inline uint32_t seen(Where where) {
    const uint32_t free=heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    uint32_t was=least[where].load(std::memory_order_relaxed);
    while(free<was && !least[where].compare_exchange_weak(was,free,std::memory_order_relaxed)) {}
    calls[where].fetch_add(1,std::memory_order_relaxed);
    return free;
}
// In the Wi-Fi task, at each frame from a node.
static inline void nodeFrame() {
    seen(NodeFrame);nodeFramesAll.fetch_add(1,std::memory_order_relaxed);
    const uint32_t now=millis();
    if(now-spanAt.load(std::memory_order_relaxed)>=100) {
        spanAt.store(now,std::memory_order_relaxed);
        const uint32_t was=span.exchange(1,std::memory_order_relaxed);
        if(was>mostSpan.load(std::memory_order_relaxed))mostSpan.store(was,std::memory_order_relaxed);
    } else span.fetch_add(1,std::memory_order_relaxed);
}
// In the Wi-Fi task, at each frame the listener hears.
static inline void listenerFrame() {seen(Listener);listenerFramesAll.fetch_add(1,std::memory_order_relaxed);}
static void sampler(void*) {
    uint32_t nodeRing[16]={},listenerRing[16]={};unsigned at=0;
    for(;;) {
        const uint32_t nodes=nodeFramesAll.load(std::memory_order_relaxed),listener=listenerFramesAll.load(std::memory_order_relaxed);
        const uint32_t before=least[Sampler].load(std::memory_order_relaxed);
        if(seen(Sampler)<before) {
            nodeFramesBefore.store(nodes-nodeRing[at],std::memory_order_relaxed);
            listenerFramesBefore.store(listener-listenerRing[at],std::memory_order_relaxed);
        }
        nodeRing[at]=nodes;listenerRing[at]=listener;at=(at+1)%16;
        lowdma::sample();
        vTaskDelay(1);
    }
}
static void begin() {
    for(auto& l:least)l.store(UINT32_MAX);
    heap_caps_register_failed_alloc_callback(lowfail::refused);
    static StaticTask_t control;static constexpr uint32_t stackBytes=4096;
    if(auto* stack=static_cast<StackType_t*>(heap_caps_malloc(stackBytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)))
        xTaskCreateStatic(sampler,"lowmark",stackBytes,nullptr,18,stack,&control);
}
// Where a slow step's time goes: the card's lookups of a maker's name, the display's writes,
// and the poll that takes a lookup's answer and rebuilds the page.
static std::atomic<uint32_t> lookups{0},lookupsFound{0},lookupMs{0},lookupWorstMs{0},writes{0},writeUs{0},writeWorstUs{0},pollWorstUs{0};
static inline void worst(std::atomic<uint32_t>& of,uint32_t now){uint32_t was=of.load(std::memory_order_relaxed);while(now>was && !of.compare_exchange_weak(was,now,std::memory_order_relaxed)){}}
static inline void lookup(uint32_t ms,bool found){lookups.fetch_add(1);lookupsFound.fetch_add(found);lookupMs.fetch_add(ms);worst(lookupWorstMs,ms);}
static inline void wrote(uint32_t us){writes.fetch_add(1);writeUs.fetch_add(us);worst(writeWorstUs,us);}
static inline void polled(uint32_t us){worst(pollWorstUs,us);}
// In loop(): the line.
static void step(bool phone,uint32_t sounds) {
    seen(Loop);
    // Each minute: each internal region with its own least, as the chip keeps them. The
    // chip's one figure for the lowest is the sum of these, each taken at its own moment.
    static uint32_t regionsAt=0;
    if(millis()-regionsAt>60000){regionsAt=millis();Serial.println("LOWREGIONS,begin=1");Serial.flush();heap_caps_print_heap_info(MALLOC_CAP_INTERNAL);fflush(stdout);Serial.println("LOWREGIONS,end=1");}
    static uint32_t toldAt=0,toldLow=UINT32_MAX,toldSounds=0;
    const uint32_t low=heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    const bool lower=low+512<toldLow;
    if(!lower && millis()-toldAt<10000)return;
    const uint32_t ms=millis()-toldAt;
    if(!lower){lowwho::tell();lowfail::tell();lowdma::tell();}
    if(!lower)Serial.printf("LOWTIME,lookups=%lu,found=%lu,lookup_ms=%lu,lookup_worst_ms=%lu,writes=%lu,write_ms=%lu,write_worst_us=%lu,poll_worst_us=%lu\n",
        static_cast<unsigned long>(lookups.exchange(0)),static_cast<unsigned long>(lookupsFound.exchange(0)),static_cast<unsigned long>(lookupMs.exchange(0)),
        static_cast<unsigned long>(lookupWorstMs.exchange(0)),static_cast<unsigned long>(writes.exchange(0)),static_cast<unsigned long>(writeUs.exchange(0)/1000),
        static_cast<unsigned long>(writeWorstUs.exchange(0)),static_cast<unsigned long>(pollWorstUs.exchange(0)));
    toldAt=millis();if(low<toldLow)toldLow=low;
    const auto take=[](Where where){const uint32_t v=least[where].exchange(UINT32_MAX,std::memory_order_relaxed);return v==UINT32_MAX?0u:v;};
    const uint32_t inNode=take(NodeFrame),inListener=take(Listener),inLoop=take(Loop),inSampler=take(Sampler);
    Serial.printf("LOWMARK,lower=%d,ms=%lu,chip_low=%u,free=%u,least=%u,in_node_frame=%u,in_listener=%u,in_loop=%u,node_frames=%lu,listener_frames=%lu,loops=%lu,"
                  "most_node_frames_100ms=%lu,node_frames_16ms_before_least=%lu,listener_frames_16ms_before_least=%lu,phone=%d,sounds=%lu\n",
                  lower,static_cast<unsigned long>(ms),static_cast<unsigned>(low),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                  static_cast<unsigned>(inSampler),static_cast<unsigned>(inNode),static_cast<unsigned>(inListener),static_cast<unsigned>(inLoop),
                  static_cast<unsigned long>(calls[NodeFrame].exchange(0)),static_cast<unsigned long>(calls[Listener].exchange(0)),static_cast<unsigned long>(calls[Loop].exchange(0)),
                  static_cast<unsigned long>(mostSpan.exchange(0)),static_cast<unsigned long>(nodeFramesBefore.load()),static_cast<unsigned long>(listenerFramesBefore.load()),
                  phone,static_cast<unsigned long>(sounds-toldSounds));
    toldSounds=sounds;calls[Sampler].store(0);
}
}
