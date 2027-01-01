#pragma once
#include "skateboard/core.h"
#include <esp_lcd_panel_ops.h>
namespace skateboard::graphics {
// A panel driven through ESP-IDF's esp_lcd whose frame the chip holds and which
// takes pixels in the host's order: a parallel RGB panel, its frame in memory
// the driver clocks out. Core's strips go to the driver as they are. A panel on
// SPI wants its bytes swapped and is not this adapter's.
class EspLcdFrameDisplay final : public Display {
public:
    // The board starts the panel and hands it over with its size.
    void attach(esp_lcd_panel_handle_t panel,Size size) {panel_=panel;size_=size;}
    // Upright: the panel's left edge is the picture's top, as a 3.5" handheld has it. The driver turns each strip as it
    // copies it into its frame, so it takes no memory. False if it cannot, and then nothing has changed.
    bool upright(bool on) {
        if(on==upright_)return true;
        if(!panel_ || esp_lcd_panel_swap_xy(panel_,on)!=ESP_OK)return false;
        if(esp_lcd_panel_mirror(panel_,false,on)!=ESP_OK){esp_lcd_panel_swap_xy(panel_,upright_);return false;}
        upright_=on;size_={size_.height,size_.width};
        return true;
    }
    Size size() const {return size_;}
    bool write(Rect rect,const uint16_t* pixels) override {
        if(!panel_ || !pixels || rect.w<=0 || rect.h<=0)return false;
        if(rect.x<0 || rect.y<0 || rect.x+rect.w>size_.width || rect.y+rect.h>size_.height)return false;
        // The end is one past the last pixel, as esp_lcd counts it.
        return esp_lcd_panel_draw_bitmap(panel_,rect.x,rect.y,rect.x+rect.w,rect.y+rect.h,pixels)==ESP_OK;
    }
private:
    esp_lcd_panel_handle_t panel_=nullptr;
    Size size_{};
    bool upright_=false;
};
}
