#pragma once
// DRIVE's four figures on a board that follows a handheld's recording and writes files of its own: the drive
// being recorded, and once it is over the drive just finished, until the next begins. As a handheld's page
// keeps a saved drive's figures in view. Before any drive, nothing.
//   time       from the handheld's first word that it records to its last, by this board's clock;
//   distance   along this board's own track (manager_track.h), which keeps its sum once closed. Nothing until
//              this drive's own files have been open, so the drive before is not shown as this one's;
//   rows       written since this drive began: the record itself counts every row since power on.
// One recording may be kept in two folders, when the card went and came back under it: the second folder's
// track begins at nothing, and the way gone before it is kept in the distance.
#include <cstdint>
namespace lookout::manager {

class Figures {
public:
    struct Shown {uint32_t seconds=0,metres=0,wifiRows=0,bleRows=0;};
    // Once a turn. `recording`: the followed handheld says it records. `open`: this board's own files are
    // open. `trackMetres`: the track's sum. The rows: as the record counts them, since power on. `folder`:
    // which drive's folder those files are in, when the caller knows it. `word`: false while the drive goes
    // on with nothing heard from the handheld (its files wait for its word): the time then stands, and takes
    // the quiet in when the handheld is heard again.
    Shown step(uint32_t nowMs,bool recording,bool open,uint32_t trackMetres,uint32_t wifiRows,uint32_t bleRows,int folder=-1,bool word=true) {
        if(recording && !was_){any_=true;opened_=false;since_=nowMs;wifiBase_=wifiRows;bleBase_=bleRows;carried_=0;}
        if(recording && open) {
            if(opened_ && folder!=folder_)carried_+=last_;     // Another folder under the same recording.
            opened_=true;folder_=folder;
        }
        if(recording && word)seconds_=(nowMs-since_)/1000;
        was_=recording;
        if(!any_)return {};
        if(opened_)last_=trackMetres;
        return {seconds_,opened_?carried_+trackMetres:0,wifiRows-wifiBase_,bleRows-bleBase_};
    }
private:
    bool was_=false,any_=false,opened_=false;int folder_=-1;
    uint32_t since_=0,seconds_=0,wifiBase_=0,bleBase_=0,carried_=0,last_=0;
};

}
