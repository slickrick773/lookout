#pragma once
// The crew's number pad: six taps on the name on the landing page open it. Each code adds a theme
// made for a friend to THEME. 0000 hides them again.
#include "section_app.h"
#include "lookout_themes.h"
#include <array>
#include <cstring>

namespace lookout {
// The first five in the order of the themes after the first ten in lookout_themes.h; the sixth
// sits among the ten (crewTheme()).
// Neither a code nor a name is written here or in the image (veil.h): a code is held as the number made
// from it, and the names, scrambled, are with the themes (crewName() in lookout_themes.h).
inline constexpr std::array<uint64_t,9> crewCodes{{
    0x147BC84EE7EB3E8Eull,0xEFDA8A23CB2DF06Bull,0x5809245F1B78187Dull,0x4FCC3B0863CEC845ull,0x1D80E24EED20F713ull,
    0x53AD7137EC8DAC6Eull,0x3713DB4EFB7F3E23ull,0x774F184FC73DA840ull,0x5208674F0B0A0954ull
}};
inline constexpr uint64_t crewHide=veil::number("0000");

class CrewApp final : public SectionApp {
public:
    static constexpr int none=-1,hide=-2;
    CrewApp(skateboard::Input& input,skateboard::Size size):SectionApp(input,size) {start();}
    void open() {wrong_=false;found_=none;setEntry("");rebuild();}
    // What the last OK found, once: a place in crewCodes, hide, or none.
    int take() {const int f=found_;found_=none;return f;}
    bool wrong() const {return wrong_;}

protected:
    uint32_t pageId() const override {return 1;}
    bool first() const override {return true;}
    Kind kind() const override {return Kind::Keyboard;}
    void build() override {
        title("CREW");
        keys(wrong_?"NOT A CODE":"CODE",true,false,8);
    }
    bool on(skateboard::Action) override {return false;}
    void typed(const char* text) override {
        found_=none;
        const uint64_t typedNumber=veil::number(text);
        for(std::size_t i=0;i<crewCodes.size();++i)if(typedNumber==crewCodes[i])found_=static_cast<int>(i);
        if(typedNumber==crewHide)found_=hide;
        wrong_=found_==none;setEntry("");
    }
private:
    int found_=none;bool wrong_=false;
};
}
