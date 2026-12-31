#pragma once
#include <cstddef>

// The 3.5" handheld's external memory: what there is, what is left alone in it, and the sizes of the pieces that only the
// firmware can measure. tests/external_memory_test.cpp adds every piece up at its fullest and fails when they no longer fit,
// or when the source takes a piece the test has not counted. The firmware refuses to build when a size here is too small.
//
// That all fits is not enough: the heap keeps its holes by size in steps, a thirty-second of the power of two below, and takes a piece only
// from a step whose every hole is large enough. So the hole a large piece leaves is as a rule too small for the same piece again, and once
// something small has been taken behind it the piece has nowhere to go, with a megabyte free. Hence, and the test tries the orders too:
// what is large is asked for once and kept. The map's room is lent to a saved drive while that is read, and stays when the card goes; the
// makers' names stay where they are while the next card's file fits there. Only names that need more are asked for anew, and what they had
// and the map's room are let go first.
namespace lookout::memory {
constexpr std::size_t total=8*1024*1024;
// What the map, the readers told on the way, the earlier drives and a saved drive read with no map's room to read it in all leave alone,
// one figure for the four of them. Every known piece is counted apart, so this is only for what the code cannot tell: what a library
// takes for a moment, and holes. The first recording's tables are the reason for its size: the largest of them must be had in one piece.
// It was 800 KB, and 1 MB for a saved drive, before the pieces were added up. With those, a board with a map and a camera file could
// read no saved drive once it had recorded, and had no map once every other piece was in use.
constexpr std::size_t leaveFree=640*1024;
// The makers' names, the largest piece: the card's vendors.bin as the card packs have it. They have their own rule, as they are read first.
constexpr std::size_t makersNames=2682774,makersLeave=1024*1024;

// What the firmware's own kinds take, in bytes on the board. src/ kinds are measured by the test itself.
constexpr std::size_t mapRoom=493184,mapKept=49328,readersAhead=25920,mapReading=1652,fatFile=4136;
constexpr std::size_t earlierHeld=3760,earlierTable=16384;
constexpr std::size_t nodeTable=45568,nodesHeld=28672,nodesFrozen=24576,bluetoothFromNodes=15872,classicsFromNodes=3076;
constexpr std::size_t spectrumWork=155152,radarRing=10240;
constexpr std::size_t uploadFound=4096,uploadIo=19728,uploadStack=16384,uploadSecrets=4096,cardPut=8952,updatePage=5224,taskList=1280;
constexpr std::size_t fileBuffer=4608,openFiles=9;
// How many of a thing the radio code keeps, where the thing itself is a kind the test can measure; the driver's record it cannot.
constexpr std::size_t networksAPass=256,probersAPass=96,beaconsAPass=384,clientsAPass=128,devicesFromNodes=64,bluetoothAPass=256,busyWaiting=96,driverRecord=96;
}
