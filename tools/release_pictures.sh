#!/bin/sh
# Draws the pictures of a release page into docs/releases/v<version>/ from the desk preview
# (previews/release_preview.cpp: made-up devices, no board asked). Needs ffmpeg. Run from the repository root.
set -e
make release-preview
out=docs/releases/v$(cat VERSION.txt); mkdir -p "$out"
png() { ffmpeg -loglevel error -y "$@" -map_metadata -1 -fflags +bitexact; }
for n in home menu alerts alert find radar spectrum nearby drive-live saved-drive-track glossary glossary-entry settings-screen air-alert air-alert-2; do png -i build/release-portrait-$n.ppm "$out/$n.png"; done
for n in home alerts; do png -i build/release-landscape-$n.ppm "$out/$n-landscape.png"; done
png -i "$out/home.png" -i "$out/alert.png" -i "$out/find.png" -filter_complex '[0]format=rgba,pad=iw+24:ih:0:0:black@0[a];[1]format=rgba,pad=iw+24:ih:0:0:black@0[b];[2]format=rgba[c];[a][b][c]hstack=inputs=3' "$out/sheet-1.png"
png -i "$out/radar.png" -i "$out/spectrum.png" -i "$out/drive-live.png" -filter_complex '[0]format=rgba,pad=iw+24:ih:0:0:black@0[a];[1]format=rgba,pad=iw+24:ih:0:0:black@0[b];[2]format=rgba[c];[a][b][c]hstack=inputs=3' "$out/sheet-2.png"
png -i "$out/alerts.png" -i "$out/air-alert.png" -i "$out/air-alert-2.png" -filter_complex '[0]format=rgba,pad=iw+24:ih:0:0:black@0[a];[1]format=rgba,pad=iw+24:ih:0:0:black@0[b];[2]format=rgba[c];[a][b][c]hstack=inputs=3' "$out/sheet-3.png"
# Over a real map: squares of downtown Chicago drawn by tools/render_squares.py, kept out of the tree.
maps=${LOOKOUT_PICTURE_MAP:-$PWD/build/map-card/maps}
# The handheld's DRIVE, where its preview is (it is not in the public copy).
if [ -f previews/handheld_map_preview.cpp ]; then
  make handheld-map-preview
  (cd build/handheld-map && ../handheld-map-preview "$maps")
  png -i build/handheld-map/release-portrait-map-chicago.ppm "$out/drive-map.png"
  # A mapped camera told, and a saved drive with its marks: over the made-up town, as made-up cameras have no place on a real map.
  png -i build/handheld-map/release-portrait-mapped-ahead.ppm "$out/mapped-alpr.png"
  png -i build/handheld-map/release-portrait-map-saved-track-cameras.ppm "$out/saved-drive-map.png"
fi
# The 4.3" board's pages, where its preview is (it is not in the public copy): HOME, DRIVE, NODES and RADAR.
if [ -f previews/manager_preview.cpp ]; then
  make manager-card-test; mkdir -p build/manager-renders
  kit=$(for n in core presentation views catalog_views canvas font5x7 skateboard; do echo kit/src/$n.cpp; done)
  c++ -std=c++17 -O2 -DLOOKOUT_SPECTRUM_WIDE=800 -Ikit/include -Isrc -Ipreviews $kit previews/manager_preview.cpp -o build/manager-pictures
  (cd build/manager-renders && ../manager-pictures)
  (cd build/manager-renders && ../manager-pictures "$maps")
  for n in home drive-chicago nodes radar; do png -i build/manager-renders/release-landscape-$n.ppm "$out/board-$n.png"; done
  mv "$out/board-drive-chicago.png" "$out/board-drive.png"
  png -i "$out/board-home.png" -i "$out/board-drive.png" -i "$out/board-nodes.png" -i "$out/board-radar.png" \
    -filter_complex '[0]format=rgba,pad=iw+32:ih+32:0:0:black@0[a];[1]format=rgba,pad=iw:ih+32:0:0:black@0[b];[2]format=rgba,pad=iw+32:ih:0:0:black@0[c];[3]format=rgba[d];[a][b]hstack[t];[c][d]hstack[u];[t][u]vstack' "$out/board-sheet.png"
fi
# The film, upright for a phone: the same walk, three times the size in the middle of 1080x1920.
(cd build && ./release-preview film && tail -2 film.txt | head -1 >> film.txt)
long=$(awk '/^duration/{t+=$2} END{print t}' build/film.txt)
ffmpeg -loglevel error -y -f concat -safe 0 -i build/film.txt -t "$long" -vf "fps=30,scale=960:1440:flags=neighbor,pad=1080:1920:60:240:black" -an \
  -c:v libx264 -preset slow -crf 14 -pix_fmt yuv420p -movflags +faststart -map_metadata -1 -fflags +bitexact -flags:v +bitexact "$out/lookout-$(cat VERSION.txt)-portrait.mp4"
