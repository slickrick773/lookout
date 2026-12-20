#pragma once
// GLOSSARY: what the words and the gear are, how all this came about, and some of its tales. Nothing
// here is live; it is for reading. The words are in glossary_text.h.
#include "glossary_text.h"
#include "section_app.h"

namespace lookout {
class GlossaryApp final : public SectionApp {
public:
    GlossaryApp(skateboard::Input& input,skateboard::Size size):SectionApp(input,size) {start();}
    // The host draws this with the theme of the whole screen, so its length is measured with that too.
    void screen(skateboard::Size whole) {screen_=whole;rebuild();}
    void open() {page_=List;rebuild();}                       // The part and the place in it are kept.
    bool reading() const {return page_==Read;}
    std::size_t part() const {return part_;}
    const skateboard::ReaderScreen& reader() const {return reader_;}

protected:
    enum Page : uint8_t {List=1,Read=5};                      // A list for each part keeps its own place: 1 to 4.
    uint32_t pageId() const override {return page_==Read?uint32_t(Read):uint32_t(List+part_);}
    bool first() const override {return page_==List;}
    Kind kind() const override {return page_==Read?Kind::Custom:Kind::List;}
    const skateboard::Screen& custom() const override {return reader_;}
    skateboard::Rect customViewport(skateboard::Size size) const override {return skateboard::ReaderScreen::viewport(size);}
    int customLimit(skateboard::Size size) const override {return reader_.limit(glossary::parts[part_],size,scale(size));}
    void build() override {
        const auto& p=glossary::parts[part_];
        if(page_==Read) {
            title(p.name);
            if(jump_>=0){scroll()=reader_.start(p,std::size_t(jump_),contentSize(),scale(contentSize()));jump_=-1;}   // Here, since this page is taller than the list.
            reader_.show(p,scroll());
            return;
        }
        title("GLOSSARY");
        tabs({glossary::parts[0].name,glossary::parts[1].name,glossary::parts[2].name,glossary::parts[3].name},part_);
        const auto window=windowedList(p.count,1);first_=window.first;
        for(std::size_t i=0;i<window.count && window.first+i<p.count;++i) {
            const auto& e=p.entries[window.first+i];
            row(e.name,e.mark);
        }
    }
    bool on(skateboard::Action action) override {
        if(page_==Read) {
            if(action==Navigate)page_=List;
        } else if(action>=TabBase && action<TabBase+glossary::parts.size())part_=action-TabBase;
        else if(action>=RowBase && action<RowBase+maxRows) {
            const std::size_t i=first_+(action-RowBase);
            if(i<glossary::parts[part_].count){page_=Read;jump_=int(i);}
        }
        return false;
    }
private:
    skateboard::Size screen_{};uint8_t page_=List;std::size_t part_=0,first_=0;
    int scale(skateboard::Size size) const {return skateboard::sized(skateboard::slick,screen_.width?screen_:size).textScale;}
    int jump_=-1;skateboard::ReaderScreen reader_;
};
}
