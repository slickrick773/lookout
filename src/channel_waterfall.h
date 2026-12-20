#pragma once
#include "channel_analyzer.h"
#include <array>

namespace lookout {
// Network counts, newest scan first. Zero is a measured cell; absent data uses the background.
class ChannelWaterfall final : public ChannelPage {
public:
    explicit ChannelWaterfall(const skateboard::WaterfallModel& model)
        :ChannelPage(model.channels,model.columns,36),model_(model) {}

    void paint(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& theme) const override {
        using namespace skateboard;
        p.fill({0,0,size.width,size.height},theme.background);
        const auto plot=plotBounds(size);
        if(plot.h<3 || !model_.columns || !model_.channels.labels)return;

        paintHeading(p,plot,"NEWEST AT TOP",theme);
        // The same colours as the blocks of the other view: faint to bright by how many networks.
        const Ramp ramp=heatRamp(theme);
        std::array<uint16_t,9> palette{};
        for(unsigned i=0;i<palette.size();++i)palette[i]=ramp[i?9+int(i)*52/8:3];
        ClippedPainter clipped(p,viewport(size));
        for(std::size_t row=0;row<model_.rows;++row) {
            const int top=plot.y+int(row)*plot.h/int(model_.rows);
            const int bottom=plot.y+int(row+1)*plot.h/int(model_.rows);
            for(std::size_t i=0;i<model_.columns;++i) {
                const auto count=model_.bins[row*model_.columns+i];
                if(count==255)continue;
                const auto col=column(plot,i);
                if(col.x+col.w<=plot.x || col.x>=plot.x+plot.w)continue;
                // Lit from above, and older scans a little dimmer.
                const uint16_t paper=theme.background;const int fade=int(row)*90/int(model_.rows);
                const uint16_t ink=blend(palette[std::min<unsigned>(8,count)],paper,fade);
                const Rect tile{col.x+1,top,col.w-1,std::max(1,bottom-top)};
                clipped.fill(tile,ink);
                if(count && tile.h>=4) {
                    clipped.fill({tile.x,tile.y,tile.w,1},blend(ink,theme.bright,90));
                    clipped.fill({tile.x,tile.y+tile.h-1,tile.w,1},blend(ink,paper,110));
                }
            }
            if(model_.ageSeconds && (row==0 || (model_.rows>=6 && row==model_.rows/2) ||
                                               (model_.rows>=3 && row+1==model_.rows))) {
                const auto age=model_.ageSeconds[row];
                char label[16];
                const auto value=age<60?age:age<3600?age/60:std::min(99u,unsigned(age/3600));
                std::snprintf(label,sizeof label,"%u%c",unsigned(value),age<60?'s':age<3600?'m':'h');
                p.label({0,std::min(top,plot.y+plot.h-18),plot.x-2,18},label,theme.muted,Align::Right,theme.textScale);
            }
        }
        if(!model_.rows)p.text(plot,"NO SAMPLES",theme.muted,theme.textScale);
        for(std::size_t i=0;i<model_.columns;++i) {
            const unsigned ch=model_.channels.labels[i];
            const auto col=column(plot,i);
            if(col.x+col.w<=plot.x || col.x>=plot.x+plot.w)continue;
            const bool selected=ch==model_.channels.selected;
            if(selected && model_.rows)clipped.fill({col.x,col.y,1,col.h},theme.border);
            paintLabel(clipped,col,ch,selected,theme);
        }
        p.fill({plot.x,plot.y+plot.h-1,plot.w,1},theme.border);
        const int inset=8;
        const int top=plot.y+plot.h+19;
        const Rect footer{inset,top,size.width-2*inset,size.height-top};
        const int swatch=std::min(8,footer.w/30);
        for(int i=0;i<9;++i)
            p.fill({footer.x+i*swatch,footer.y+(footer.h-10)/2,swatch,10},palette[i]);
        const int legend=9*swatch+6;
        const int selectionWidth=64;
        p.label({footer.x+legend,top,footer.w-legend-selectionWidth,footer.h},"0-8+ NETWORKS",theme.muted,Align::Left,theme.textScale);
        {
            char selected[12];
            std::snprintf(selected,sizeof selected,"CH %u",unsigned(model_.channels.selected));
            p.label({footer.x+footer.w-selectionWidth,top,selectionWidth,footer.h},selected,theme.text,Align::Right,theme.textScale);
        }
        paintScrollPosition(p,plot,theme);
        if(model_.stale) {
            const Rect banner{plot.x+(plot.w-78)/2,plot.y+(plot.h-24)/2,78,24};
            p.fill(banner,theme.background);
            p.text(banner,"STALE",theme.warning,theme.textScale);
        }
    }
private:
    const skateboard::WaterfallModel& model_;
};
}
