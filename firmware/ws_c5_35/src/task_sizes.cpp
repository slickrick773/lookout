// The stack of a task the framework makes for itself, where it is far larger than the task has ever used. The
// framework comes compiled, so its own setting is out of reach; the linker sends every task's making through here
// (--wrap in platformio.ini) and all but this one go on as they came.
//
// This runs before setup(): no globals that need building, and no Serial.
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <cstring>
namespace {
// Arduino's build gives it 8,704 bytes. Of those 600 were used at the most (263 readings, TASKS on the serial
// line). The maker's own size for it is this one.
constexpr uint32_t timerStack=4096;
}
extern "C" {
BaseType_t __real_xTaskCreatePinnedToCore(TaskFunction_t,const char*,uint32_t,void*,UBaseType_t,TaskHandle_t*,BaseType_t);
BaseType_t __wrap_xTaskCreatePinnedToCore(TaskFunction_t code,const char* name,uint32_t stack,void* with,UBaseType_t priority,TaskHandle_t* made,BaseType_t core) {
    if(name && stack>timerStack && !std::strcmp(name,"esp_timer"))stack=timerStack;
    return __real_xTaskCreatePinnedToCore(code,name,stack,with,priority,made,core);
}
}
