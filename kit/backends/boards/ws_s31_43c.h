#pragma once
// Waveshare ESP32-S31-Touch-LCD-4.3C, built with ESP-IDF (the chip has no
// Arduino core): an 800 by 480 parallel RGB panel whose frame lives in PSRAM,
// a GT911 touch chip on I2C, a PCF85063 clock on the same bus, and a backlight
// on PWM. Pins from the maker's table. The card, sound, motion and the other
// buses are not this file's.
#include "skateboard/core.h"
#include "graphics/upright.h"
#include "input/contact_tracker.h"
#include "input/gt911.h"
#include "clock/pcf85063.h"
#include "power/bq27220.h"
#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <driver/ledc.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
namespace skateboard::boards {
class WsS3143c {
public:
    // The glass is scanned lying on its side. Upright its left edge is the top: the caller turns the display
    // (EspLcdFrameDisplay::upright) and then says so here, for the touch.
    static constexpr Size landscape{800,480},portrait{480,800};
    static constexpr Size initialScreen=landscape;
    Size screen() const {return upright_?portrait:landscape;}
    void upright(bool on) {upright_=on;}
    bool isUpright() const {return upright_;}

    static constexpr int pixelClock=40,dataEnable=43,hsync=44,vsync=45,backlightPin=47;
    static constexpr int sda=0,scl=1,touchInterrupt=2,touchReset=46;
    static constexpr uint16_t clockAddress=0x51,gaugeAddress=0x55;
    static constexpr int dataPins[16]={8,9,10,11,12, 13,14,15,16,17,18, 19,33,34,35,36};   // Blue, green, red; low bit first.

    // The light is held dark, the panel started on a black frame, then the
    // touch chip found. False only if the panel did not start: a board whose
    // touch chip is silent still draws, and touched() says so.
    bool begin() {
        light(0);
        esp_lcd_rgb_panel_config_t config{};
        config.clk_src=LCD_CLK_SRC_DEFAULT;
        config.timings.pclk_hz=26000000;
        config.timings.h_res=landscape.width;config.timings.v_res=landscape.height;
        config.timings.hsync_pulse_width=4;config.timings.hsync_back_porch=8;config.timings.hsync_front_porch=8;
        config.timings.vsync_pulse_width=4;config.timings.vsync_back_porch=8;config.timings.vsync_front_porch=8;
        config.timings.flags.pclk_active_neg=1;
        config.data_width=16;
        config.in_color_format=LCD_COLOR_FMT_RGB565;config.out_color_format=LCD_COLOR_FMT_RGB565;
        config.num_fbs=1;
        config.dma_burst_size=128;
        config.hsync_gpio_num=pin(hsync);config.vsync_gpio_num=pin(vsync);config.de_gpio_num=pin(dataEnable);config.pclk_gpio_num=pin(pixelClock);
        config.disp_gpio_num=GPIO_NUM_NC;
        for(unsigned i=0;i<16;++i)config.data_gpio_nums[i]=pin(dataPins[i]);
        config.flags.fb_in_psram=1;
        if(esp_lcd_new_rgb_panel(&config,&panel_)!=ESP_OK){panel_=nullptr;return false;}
        if(esp_lcd_panel_reset(panel_)!=ESP_OK || esp_lcd_panel_init(panel_)!=ESP_OK)return false;
        beginTouch();
        return true;
    }
    esp_lcd_panel_handle_t panel() const {return panel_;}
    // The board's one I2C bus, for whoever reads its other parts. Null if it was not made.
    i2c_master_bus_handle_t bus() const {return bus_;}
    bool touched() const {return touch_.device!=nullptr;}
    // The board's clock chip, which keeps time through a power cut only with a cell in its holder.
    // clockRead is false when the chip has lost its time, or is not there.
    bool clocked() const {return clock_.device!=nullptr;}
    bool clockRead(clock::Pcf85063::Time& out) {return clock_.device && clock::Pcf85063::read(clock_,out);}
    bool clockWrite(const clock::Pcf85063::Time& time) {return clock_.device && clock::Pcf85063::write(clock_,time);}

    // The fuel gauge beside the battery connector. gaugeRead is false when it is not there or the bus failed;
    // whether what it says is a cell is the caller's to judge (power::Bq27220::plausible).
    bool gauged() const {return gauge_.device!=nullptr;}
    bool gaugeRead(power::Bq27220::Reading& out) {return gauge_.device && power::Bq27220::read(gauge_,out);}
    // The cell size it reckons with, and the setting of it, a step at a call (power::Bq27220Size).
    bool gaugeDesign(uint16_t& mah) {return gauge_.device && power::Bq27220::design(gauge_,mah);}
    void gaugeSet(power::Bq27220Size& size,uint32_t now) {if(gauge_.device)size.step(gauge_,now);}

    void show() {light(level_);}
    // Backlight level, 0 to 100 percent. Kept for show() if the light is still dark.
    void brightness(uint8_t percent) {level_=percent>100?100:percent;if(lit_)light(level_);}

    static constexpr uint32_t sampleIntervalMs=12;
    bool touchEvent(uint32_t now,uint32_t generation,PointerEvent& event) {
        using input::ContactStatus;
        auto status=ContactStatus::Unavailable;
        Point point{};
        if(touched() && (!sampled_ || uint32_t(now-lastSampleAt_)>=sampleIntervalMs)) {
            sampled_=true;lastSampleAt_=now;
            const auto sample=reader_.read(touch_);
            status=sample.status;
            // The chip is set for the panel's own size and way up; anything outside it is a fault.
            point={static_cast<int16_t>(sample.x),static_cast<int16_t>(sample.y)};
            if(status==ContactStatus::Contact && !contains({0,0,landscape.width,landscape.height},point.x,point.y))status=ContactStatus::Error;
            if(upright_)point=graphics::uprightPoint(point,landscape.height);
        }
        // Advance generation and stale-contact handling even between bus reads.
        return contact_.update(status,point,now,generation,event);
    }
private:
    static constexpr gpio_num_t pin(int number) {return static_cast<gpio_num_t>(number);}
    struct TouchBus {
        i2c_master_dev_handle_t device=nullptr;
        bool read(uint16_t reg,uint8_t* out,std::size_t length) {
            const uint8_t at[2]={static_cast<uint8_t>(reg>>8),static_cast<uint8_t>(reg)};
            return i2c_master_transmit_receive(device,at,2,out,length,20)==ESP_OK;
        }
        bool write(uint16_t reg,uint8_t value) {
            const uint8_t bytes[3]={static_cast<uint8_t>(reg>>8),static_cast<uint8_t>(reg),value};
            return i2c_master_transmit(device,bytes,3,20)==ESP_OK;
        }
    };
    struct ClockBus {
        i2c_master_dev_handle_t device=nullptr;
        bool read(uint8_t reg,uint8_t* out,std::size_t length) {return i2c_master_transmit_receive(device,&reg,1,out,length,20)==ESP_OK;}
        bool write(uint8_t reg,const uint8_t* bytes,std::size_t length) {
            uint8_t all[8];
            if(length>sizeof all-1)return false;
            all[0]=reg;for(std::size_t i=0;i<length;++i)all[1+i]=bytes[i];
            return i2c_master_transmit(device,all,length+1,20)==ESP_OK;
        }
    };
    // The PWM is the wrong way up on this board: the pin low is the light on.
    void light(uint8_t percent) {
        if(!lightMade_) {
            ledc_timer_config_t timer{};
            timer.speed_mode=LEDC_LOW_SPEED_MODE;timer.duty_resolution=LEDC_TIMER_10_BIT;timer.timer_num=LEDC_TIMER_0;
            timer.freq_hz=5000;timer.clk_cfg=LEDC_AUTO_CLK;
            ledc_channel_config_t channel{};
            channel.gpio_num=backlightPin;channel.speed_mode=LEDC_LOW_SPEED_MODE;channel.channel=LEDC_CHANNEL_0;
            channel.timer_sel=LEDC_TIMER_0;channel.duty=0;channel.flags.output_invert=1;
            lightMade_=ledc_timer_config(&timer)==ESP_OK && ledc_channel_config(&channel)==ESP_OK;
            if(!lightMade_)return;
        }
        ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,1023u*percent/100);
        ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0);
        lit_=percent!=0;
    }
    void beginTouch() {
        // The chip takes its address from its interrupt line as it leaves reset: low is 0x5D.
        gpio_config_t out{};
        out.pin_bit_mask=1ULL<<touchInterrupt | 1ULL<<touchReset;out.mode=GPIO_MODE_OUTPUT;
        gpio_config(&out);
        gpio_set_level(pin(touchInterrupt),0);gpio_set_level(pin(touchReset),0);
        vTaskDelay(pdMS_TO_TICKS(12));
        gpio_set_level(pin(touchReset),1);
        vTaskDelay(pdMS_TO_TICKS(60));
        gpio_config_t in{};
        in.pin_bit_mask=1ULL<<touchInterrupt;in.mode=GPIO_MODE_INPUT;
        gpio_config(&in);
        i2c_master_bus_config_t config{};
        config.i2c_port=0;config.sda_io_num=pin(sda);config.scl_io_num=pin(scl);
        config.clk_source=I2C_CLK_SRC_DEFAULT;config.glitch_ignore_cnt=7;config.flags.enable_internal_pullup=1;
        if(i2c_new_master_bus(&config,&bus_)!=ESP_OK){bus_=nullptr;return;}
        if(i2c_master_probe(bus_,clockAddress,20)==ESP_OK) {
            i2c_device_config_t device{};
            device.dev_addr_length=I2C_ADDR_BIT_LEN_7;device.device_address=clockAddress;device.scl_speed_hz=400000;
            if(i2c_master_bus_add_device(bus_,&device,&clock_.device)!=ESP_OK)clock_.device=nullptr;
        }
        if(i2c_master_probe(bus_,gaugeAddress,20)==ESP_OK) {
            i2c_device_config_t device{};
            device.dev_addr_length=I2C_ADDR_BIT_LEN_7;device.device_address=gaugeAddress;
            device.scl_speed_hz=100000;                         // Faster than this it wants a byte at a time.
            if(i2c_master_bus_add_device(bus_,&device,&gauge_.device)!=ESP_OK)gauge_.device=nullptr;
        }
        for(const uint16_t address:{uint16_t(0x5D),uint16_t(0x14)}) {
            if(i2c_master_probe(bus_,address,20)!=ESP_OK)continue;
            i2c_device_config_t device{};
            device.dev_addr_length=I2C_ADDR_BIT_LEN_7;device.device_address=address;device.scl_speed_hz=400000;
            if(i2c_master_bus_add_device(bus_,&device,&touch_.device)!=ESP_OK)touch_.device=nullptr;
            return;
        }
    }
    esp_lcd_panel_handle_t panel_=nullptr;
    i2c_master_bus_handle_t bus_=nullptr;
    TouchBus touch_;
    ClockBus clock_,gauge_;
    input::Gt911 reader_;
    input::ContactTracker contact_;
    bool lightMade_=false,lit_=false,sampled_=false,upright_=false;
    uint8_t level_=100;
    uint32_t lastSampleAt_=0;
};
}
