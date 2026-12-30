# Maps on Lookout

Put a map on the card and DRIVE shows it under the way you drove. It works on the handheld and on the 4.3" board, with no phone and no internet.

No map comes with Lookout, because everybody drives somewhere else. You make your own once, free, on a Mac or a Linux computer.

**You need:** a handheld on v0.8.0 or later, or a 4.3" board on v0.7.0 or later (v0.8.0 for plate readers), a microSD card formatted FAT32, a card reader, and a GPS on the handheld. A map does not go
to the card through the board's cable.

## Make a map

1. **Get the map's data.** Download your state or country as an `.osm.pbf` file from [Geofabrik](https://download.geofabrik.de/). It is
   OpenStreetMap's data.
2. **Pick your area.** Four numbers in degrees: its south, west, north and east edges. On
   [openstreetmap.org](https://www.openstreetmap.org/export), Export shows them for what is on the screen. Start with one city.
3. **Get this project's files.** On its GitHub page: Code, Download ZIP. Unzip it and open a terminal in that folder.
4. **Set up the tool, once.** On a Mac with [Homebrew](https://brew.sh):

   ```sh
   brew install cairo pkg-config
   ```

   On Ubuntu:

   ```sh
   sudo apt install python3-venv python3-dev gcc libcairo2-dev pkg-config
   ```

   Then on either:

   ```sh
   python3 -m venv build/map-tools
   . build/map-tools/bin/activate
   python3 -m pip install numpy pycairo
   ```

5. **Make it.** Put the card in the computer, then:

   ```sh
   python3 tools/make_map.py illinois-latest.osm.pbf "CHICAGO" --box 41.80 -87.75 41.95 -87.58 --card /Volumes/CARD
   ```

   Put your own file, map name, four numbers (south, west, north, east) and card in place of these. Give the
   file's whole path, such as `~/Downloads/illinois-latest.osm.pbf`, unless you moved it into this folder. A card is under `/Volumes` on a
   Mac, and under `/media/` and your user name on Ubuntu. The tool draws the map, puts it on the card as `maps/chicago.map` and reads it back. A state's file takes a few minutes.
6. **Eject the card**, put it in the board, and restart the board.

In a new terminal, run the `activate` line again before making another map.

**How much room:** a wide map of 10,187 squares is 51 MB on the card. While it is being drawn it needs about thirty times that on the computer.

**How many:** up to sixteen maps on a card. Each board reads its own card, so for two boards, copy the `maps` folder to both.

## On the handheld

With a map on its card, DRIVE opens on it.

- **An arrow** is you, moving, and points the way you go. **A dot** is you, stopped. **The checkered flag** is the end of the drive you just
  finished; it goes once you have left that spot.
- **FOLLOW** keeps you in the middle. Without it, the page shows the whole drive, until that is too long for the map; then it keeps
  you in the middle too.
- **CHANNELS** shows the channel strips in place of the map. **MAP** brings it back.
- After a start the map can take half a minute: the makers' names are read from the card first.
- A saved drive's own page shows its track with no map under it.

On the 4.3" board the place is the handheld's, told by radio. A new recording starts a new line, as on the handheld. It has no
flag, and after STOP the line goes on with you. The dot there
can also mean the handheld has not been heard for thirty seconds.

## If there is no map

| DRIVE says | Why |
| --- | --- |
| Nothing: only the channels, as before | The handheld found no map. It must be a `.map` file in the card's `maps` folder |
| NO MAP ON THE CARD | The same, on the 4.3" board |
| NO MAP PACK COVERS THIS PLACE | You are outside the area you picked |
| NO PLACE HEARD YET | No GPS fix yet. On the 4.3" board also: no handheld heard. Turn SHARE POSITION on, on the handheld |
| THE WAY IS WIDER THAN THE MAP: FOLLOW | On the 4.3" board: the drive is too long to show whole. Press FOLLOW |
| DRIVE TOO LONG TO SHOW WHOLE | The same on the handheld, which follows you by itself. The map is still there |

SETTINGS, ABOUT lists the maps it found. With more than six it names five and counts the rest.

A map made before v0.7.0 is a folder of pictures. The 4.3" board still reads those; the handheld does not. Make one file of it with
`python3 tools/map_pack.py pack /Volumes/CARD/maps/chicago`, which puts `chicago.map` beside it, then take the old folder off.

## Plate readers on the map

The map can also mark where volunteers have put plate readers on [OpenStreetMap](https://www.openstreetmap.org/copyright). A mark is a small
diamond. Closer in, it has a line for each way it looks, if the mapper said so. It means somebody mapped one there, and nothing more:

- Some readers are missing from the data, some have been moved, and some are gone. **No mark does not mean no reader.**
- It is not something Lookout heard. A mark makes no sound, raises no alert and is in no list.
- Zoomed far out there are no marks, and the page says so. Press FOLLOW to come closer.

You make this file too, with the same `.osm.pbf` file and the same tool:

```sh
python3 tools/make_cameras.py "ILLINOIS" illinois-latest.osm.pbf --card /Volumes/CARD
```

Put your own area, file and card in place of these. For more than one state, name each file, one after the other. It goes on the card as
`maps/cameras.cam`, beside your maps, and does not count as one of the sixteen. The marks are drawn on a map, so you need one of those too.
Restart the board.

The marks are as old as the file they came from. For newer ones, download it again and run the command again. To be rid of them, take
`cameras.cam` off the card.

## Whose data it is

Maps and marks are made from OpenStreetMap's data, © OpenStreetMap contributors, under the
[Open Database License](https://opendatacommons.org/licenses/odbl/1-0/). The board says so on its page. Using them yourself asks nothing of you.
If you give a map or a plate reader file to someone else, say whose data it is and give them that link. Leave a plate reader file under the
same licence.
