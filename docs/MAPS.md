# Maps, plate readers and city cameras

You make two files on a computer, once and free, and put them on the card of either handheld. A web page does it, with nothing to install. They give you:

- **A map** under the way you drive, with no phone and no internet.
- **Marks** where volunteers have mapped plate readers and police and city cameras.
- **A word before you pass a mapped camera,** about ten seconds ahead.

None of it comes with Lookout, because everybody drives somewhere else.

## What you need

- Lookout v0.9.0 or later on the board. v0.8.0 has only the map and the plate readers' marks.
- A microSD card formatted FAT32, and a card reader. A card of 32 GB or less usually is. A bigger one usually is not, and formatting it erases it.
- A computer with Chrome or Edge, not a phone.
- A GPS on the 3.5" handheld: [which one](../README.md#start-here).
- **For the 4.3" handheld, a 3.5" handheld close by:** the 4.3" one has no GPS. On the 3.5" handheld open SETTINGS, NODES + PHONE, FLEET, and turn on **NODES** and
  **SHARE POS**. On a new one both are off. Until you [pair the two](PAIR_YOUR_BOARDS.md), anyone near can read where you are.
  [More](BOARD_43.md#set-it-up).

<a id="in-your-browser"></a>

## In your browser

1. Put the card in the computer, and open [the map maker](https://slickrick773.github.io/lookout/maps/).
2. Type your town and state, press **Find**, and pick your town. You can also take about ten miles round it.
3. Press **Make my map** and wait. A big city takes longer. The page shows you the map.
4. Press **Save to card** and pick the card. If the browser will not take the whole card, pick the folder named `maps` on it. Allow it to save.
5. If it asks about a map or cameras already there, read that, then press Save.
6. When it says **Saved and checked**, eject the card, put it in the handheld and turn it on.

What you type, and the area you pick, go to public OpenStreetMap servers. What is on your card stays on your computer. If the browser cannot write to
the card, press **Download the files instead** and put them in a folder named `maps` on it.

**A camera nobody has mapped?** Under the map, press **Add places of your own**: [how](#add-a-list-of-your-own).

The page needs the internet. To make a map without it there is the map maker below.

## Make them

This is the other way: a map maker that runs on your own computer, from a whole state's map data. It needs a Mac, or a computer with Ubuntu, not Windows.


1. **Get your state's map data.** Open [Geofabrik's list](https://download.geofabrik.de/). For a US state press North America, then United States
   of America. Beside your state, or your country, press **.osm.pbf**. Wait until it has finished.
2. **Get this project's files.** On [its GitHub page](https://github.com/slickrick773/lookout) press **Code**, then **Download ZIP**. Open the ZIP
   so that it becomes a folder.
3. **Open a terminal in that folder.** It is a window where you type a line and press Enter.
   - On a Mac: open the app named Terminal. Type `cd` and a space, drag the folder into the window, and press Enter.
   - On Ubuntu: open the folder, right-click an empty part of it, and choose Open in Terminal.
4. **Put the card in the computer.**
5. **Paste this line and press Enter.** It starts the map maker:

   ```sh
   python3 tools/map_helper.py
   ```

   **The first time on a Mac:** if it offers to install developer tools, press Install, wait until it is done, and paste the line again. If a line
   answers `command not found: brew`, set up [Homebrew](https://brew.sh): paste the line that page shows, and do what it says to the end. Then paste
   the lines again.

   If it says that something is missing, paste the lines it shows one at a time, and wait for each to finish. The last one starts it again.
   - If you are asked for your computer's password, type it and press Enter. **Nothing shows while you type.**
   - If you are asked whether to continue, type `y` and press Enter.
   - If a Mac asks whether Terminal may use your Downloads folder or the card, allow it.
6. **Answer its questions.**
   - **Which state file?** Type its number, or drag the file into the window.
   - **Which town?** Type its name. If several have that name, it lists them.
   - **How much of it?** The town itself, or about ten miles round it too.
   - **Which card?** Type its number. 0 leaves the files on the computer.
   - **A list of your own?** Type no, unless you have [made one](#add-a-list-of-your-own).
   If the card has another state's camera file, it also asks whether to replace it. A card holds one: yes swaps the marks, no keeps the old ones and
   adds only the map. [For several states](#for-people-who-know-a-terminal) there is another way.
7. **Read what it says it will do, and type yes.** It takes minutes, not seconds. To stop, hold Ctrl and press C once.
8. **Eject the card, put it in the board, and restart the board.** DRIVE shows the map once you are in that area.

The card's `maps` folder now has your map, and `cameras.cam`, which holds the marks of the whole state file. An older `cameras.cam` and a map of the
same name are replaced. Nothing else on the card is touched.

- **A second board:** copy both files from `lookout-maps`, a folder inside this project's folder, into a folder named `maps` on its card.
- **A second town:** do steps 3 to 8 again. A board reads up to sixteen maps and one `cameras.cam`.
- **Newer marks:** download the state's file again, then do steps 3 to 8. **No marks:** delete `cameras.cam` from the card.
- **The map stops where your state file stops.** Past the state line it is blank.

<a id="plate-readers-on-the-map"></a>

## What each mark on the map means

<a id="cameras-on-the-map"></a>

![The marks on the map, with what each is](map-legend.png)

The colours are a new board's. Another theme has its own, but the shapes stay the same.

**Cameras, from the map file.** Somebody mapped a camera there on [OpenStreetMap](https://www.openstreetmap.org/copyright), the map of the world that
volunteers make. Lookout did not hear it. The page says how old the marks are, on DRIVE for a few seconds.

| Mark | What it is | Do you get a warning? |
| --- | --- | --- |
| Hollow diamond | A plate reader (ALPR), such as a Flock camera. It reads the plates that go by | Yes: MAPPED ALPR |
| Hollow diamond with short lines | The same, closer in. Each line points a way it looks. No line: the mapper did not say | Yes: MAPPED ALPR |
| Solid triangle, point down | A camera run by a police department, or by a town, city, village or county itself. It watches a place; it is not known to read plates | Yes: MAPPED CITY CAM |
| Diamond with a solid middle | A plate reader and a police or city camera on one pole, or too close together to draw apart: come closer. Its lines are the plate reader's | Yes: MAPPED ALPR |
| Question mark | A place from [your own list](#add-a-list-of-your-own). Nobody has confirmed a camera there | No |

**You and your drive.**

| Mark | What it is |
| --- | --- |
| Arrow | You, moving. It points the way you go |
| Round dot | You, stopped, or your direction is not known yet |
| Solid line | Where you drove |
| Dashed line | No GPS there. It joins the last place known to the next one |
| Square with a hole, green | Where the drive began |
| Checkered flag | Where it ended |
| Square with **!**, red | On a saved drive: a HIGH alert, where Lookout heard it loudest. Tap it to see what it was |
| Square with a number, red | That many alerts close together, at least one of them HIGH |
| Square with **!** or a number, yellow | On a saved drive: the same for MED alerts |
| Plain square, yellow | On the 4.3" handheld's DRIVE: another 3.5" handheld. Grey: not heard lately |

**Drones near you, on DRIVE.** Only those that send Remote ID, where they say they are.

| Mark | What it is |
| --- | --- |
| Four rotors, DRONE | A drone. Hollow: not heard for 15 seconds. After a minute it is gone |
| Person, PILOT | Where its pilot is now |
| **H**, TOOK OFF or FIXED AT | It gives this place and not where its pilot is now |
| Yellow dashed line | Joins a drone and its pilot, or its **H** |
| Yellow arrow with a distance | A drone out of sight: that way, so far from you. Press - to see further |

Saved drives do not keep them. Turning off DRONE ID in SETTINGS, ALERTS hides them.

Under the marks is the map: grey lines are roads, with their names, dark green is parks, dark blue is water. The bar at the bottom is the scale.
Your own line is drawn over the marks, so one on your road can be half hidden.

**What is not marked, and why a mark can be missing:**

- **No mark does not mean no camera.** Many are not mapped, some have been moved, and some are gone.
- Left out: traffic cameras, a shop's or a home's, and any but a plate reader whose mapper did not say who runs it.
- **Zoomed out, marks go away** so that they do not cover the map: triangles and question marks first, then the diamonds. The page says so.
  Press +, or CLOSER on a saved drive.
- A question mark too close to a camera's mark is not drawn until you come closer.
- SETTINGS, ABOUT says how many of each the file holds and how old it is.

## Add a mark that is missing

You add it to OpenStreetMap, and then it is there for everybody.

1. **Go by what you have seen yourself.** Do not copy from another map or a list: OpenStreetMap does not take that without permission.
2. On [openstreetmap.org](https://www.openstreetmap.org/) press **Sign Up**. It is free, and the name you pick is shown beside what you add.
3. Zoom in close on the place and press **Edit**. Press **Point**, then click where the pole stands.
4. In the box on the left type `surveillance`, and choose **Surveillance**.
5. Under **Surveillance Type** choose **Automatic License Plate Reader**, or **Camera** for any other.
6. Under **Direction** type which way it looks, if you know: 0 is north, 90 east, 180 south, 270 west.
7. **For a police or city camera, say who runs it,** or Lookout leaves it out. At the bottom, under **Tags**, press the plus sign. Type
   `operator` on the left, and who it is on the right, such as `Example Police Department` or `City of Example`.
8. Press **Save**, say in a few words what you added, and press **Upload**.

If a camera is gone for good, click its point in the same editor and delete it. A day or two later, make your map again [in your browser](#in-your-browser).

## Add a list of your own

Some towns publish where they paid for cameras. Such places get a question mark on your map, because a purchase on paper is not a camera on a pole.

**In [the map maker on the web](#in-your-browser):**

1. Zoom in close on [openstreetmap.org](https://www.openstreetmap.org/), right-click the place and choose **Show address**. Copy the two numbers on the left. In America
   the second begins with a minus: keep it.
2. Press **Add places of your own**, and paste them in the box. One place to a line. After a second comma you can write yourself a note. Two made-up places:

   ```text
   0.501,0.502,corner of First and Main
   0.507,0.498,by the library
   ```

3. Press **Save to card**, as before. You can add places before or after you make the map. What is on the card stays. Untick **Keep** to take old places off.
4. Press **Save this list** to keep it as `my-list.txt`. Next time, press **Open a list**. The page forgets your places when you close it, and sends them nowhere.

**With the map maker on your own computer:** save the same list as `my-list.txt`, as plain text, and do steps 3 to 8 of [Make them](#make-them). When it asks for a list of
your own, type yes, and drag the file into the window.

**Keep the file.** A new `cameras.cam` made on your computer without it has none of your places.

A place within 40 m of a mapped camera is left out: it is that camera.

## What each board does

- **A finished drive** keeps its line and its checkered flag until you are about 500 feet from there.
- **DRIVE opens on you** and keeps you in the middle. **+** and **-** zoom, and a finger moves the map.
- One button is **WHOLE**, for the whole drive, then **ME**, back to you. When a drive is too long to show whole, the map stays with you.
- **The 4.3" handheld knows only what it hears from the 3.5" handheld,** so its line, flag and bar can come late or stop short:
  [why](BOARD_43.md#the-line-the-flag-and-the-bar).

### Told before you pass a camera

About ten seconds before a mapped camera, a bar says **AHEAD**, or **HERE** when you are beside it:

- **MAPPED ALPR:** a plate reader. Two falling notes.
- **MAPPED CITY CAM:** a police or city camera. One short note.

With both on one pole, MAPPED ALPR. **Not being told does not mean there is no camera.**

- One sound a minute at most, but a plate reader's never waits for a city camera's.
- It needs a GPS fix, `cameras.cam` on the card, and you moving, but no map. It goes by your direction, so one round a corner is told late,
  and one close beside your street may be told too.
- The bar is an outline: it is from the map. An alert's is filled: that was heard.
- Each is told once, then not until four hours after you were last near it. Some close together are told as one.
- A question mark is never told.
- Tap the bar to dismiss it. Hold it to open DRIVE.
- To switch one off: SETTINGS, ALERTS, MAPPED ALPR or MAPPED CITY CAMS, on each board. TELL ME at NOTHING stops both. ALERT BEEP off stops
  that board's notes, and its alert beeps.
- The 4.3" handheld tells of none with no 3.5" handheld near, or one without a GPS fix.
- NO MEMORY FOR IT NOW on those rows, on the 3.5" handheld: none is told. Restart it if that stays.

## A saved drive's map

FILES, DRIVES, a drive, TRACK shows a saved drive on your map, with the marks the card has now. A red or yellow square is what Lookout
heard on that drive: tap it. [Every mark](#cameras-on-the-map)

**The page opens on the whole drive, so a long one has no marks at first.** Press CLOSER, at the left of the map:

- It goes in to where every kind of camera is marked, round the first thing Lookout heard, or the start if it heard nothing.
- Tap the map to move along the drive: the place you tap comes to the middle. Let the map finish drawing before the next tap.
- WHOLE takes you back out.

There is no CLOSER when the drive is already shown that close, or when no map on the card holds it.

A drive of many miles is shown whole on plain ground, with no map, until you press CLOSER. NO MAP HERE means you moved past the edge of your map:
tap back, or press WHOLE.

NO MEMORY TO READ IT, on the 3.5" handheld: the drive is safe on the card. Press TRACK again, or restart.

## If something looks wrong

### If there is no map

| The board says | What it means, and what to do |
| --- | --- |
| Nothing: DRIVE has only the channels | Wait half a minute, then look on the card for a `.map` file in the folder `maps` |
| NO MEMORY FOR A MAP | Your map is there, but no memory for it. The 3.5" handheld keeps trying: if the words stay, restart it |
| NO MAP PACK COVERS THIS PLACE | You are outside the area you picked. Make a map of this place too |
| NO MAP SQUARES HERE | The card was taken out, or its map is damaged. Put the card back, or copy the map again |
| NO PLACE HEARD YET | No GPS fix yet. On the 4.3" handheld also: no 3.5" handheld heard. Are NODES and SHARE POS both on, [on the 3.5" handheld](#what-you-need)? |
| DRIVE TOO LONG TO SHOW WHOLE | The map stays with you instead. Nothing is wrong |

**A map made before v0.7.0** is a folder of pictures, which the 3.5" handheld does not read. To make it one file, do steps 2 to 4 of
[Make them](#make-them), type `python3 tools/map_pack.py pack` and a space, drag the old map's folder in from the card, and press Enter. The new
file, ending in `.map`, is beside the folder. Then take the folder off.

### If there are no marks

| The board says | What it means, and what to do |
| --- | --- |
| Nothing: a map with no marks | None is mapped in the part you see, or there is no `cameras.cam` in the card's `maps` folder. If there is, SETTINGS, ABOUT has a line PLATE READERS |
| NOT SHOWN THIS FAR OUT, NOT SHOWN SO FAR OUT | The page is too far out for them. Press +, or CLOSER on [a saved drive](#a-saved-drives-map) |
| SOME CAMERAS NOT SHOWN, SOME PLATE READERS NOT SHOWN | There are too many here, or the card has not given them yet. Wait a moment, then press +, or CLOSER on a saved drive |
| PLATE READERS AS MAPPED, CAMERAS MAPPED, ? A CAMERA BOUGHT, NOT CONFIRMED | Nothing is wrong: it says what the marks are, and how old |

### What the map maker says

Most of its messages say what to do. These need a word more, and the last is the computer's own.

| It says | What to do |
| --- | --- |
| YOUR FILE HAS NOTHING IN ABOUT … OF THIS MAP | That part is past the state line, water or empty land. If that is fine, type yes. If not, type no, do step 5 again, and pick the town itself |
| of them on this map | How many of your own list's places are. If there should be more, look for a missing minus |
| cannot be used: the boards read only a card formatted FAT32 | Use another card, or format this one yourself, which erases it |
| That card cannot be written | Slide the small switch on the card's holder off LOCK. On a Mac, also allow Terminal in System Settings, Privacy & Security, Files & Folders |
| `can't open file`, `No such file or directory` | The terminal is not in the project's folder. Do step 3 again |

## Whose data it is

Maps and marks are made from OpenStreetMap's data, © OpenStreetMap contributors, under the
[Open Database License](https://opendatacommons.org/licenses/odbl/1-0/). If you give a file to someone else, say whose data it is, give them that link, and
leave a camera file under the same licence. If your own list is in it, check that the list's owner lets you pass it on.

## For people who know a terminal

The map maker runs two tools. They take any box, any name, and the marks of several states. After the map maker has run once:

```sh
. build/map-tools/bin/activate
python3 tools/make_map.py example-latest.osm.pbf "EXAMPLETON" --box 0.48 0.47 0.52 0.53 --card /Volumes/CARD
python3 tools/make_cameras.py "EXAMPLE" example-latest.osm.pbf --spots my-list.txt --card /Volumes/CARD
```

The box is the south, west, north and east edges in degrees: Export on [openstreetmap.org](https://www.openstreetmap.org/export) shows them. For the marks
of several states, give `make_cameras.py` each file in turn. `make_map.py` takes one. On Ubuntu a card is under `/media/` and
your user name.
