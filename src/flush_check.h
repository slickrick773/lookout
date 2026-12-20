#pragma once
#include <cerrno>

namespace lookout {
// The card library's file flushes without saying whether the bytes arrived: its flush returns
// nothing. A writer that calls that a sync tells the storage owner the bytes are safe when
// the card may have gone, and the owner then lets them go for good (a handheld,
// 2026-12-13: two journal records in neither file after a pull). What the flush leaves
// behind is the system's error number, so that is what is read: cleared, flushed, looked at.
template<typename File> bool flushReached(File& file) {
    errno=0;
    file.flush();
    return errno==0;
}
}
