#!/bin/sh
# Draws the pictures of a release page into docs/releases/v<version>/ from the desk preview
# (previews/release_preview.cpp: made-up devices, no board asked). Needs ffmpeg. Run from the repository root.
set -e
make release-preview
out=docs/releases/v$(cat VERSION.txt); mkdir -p "$out"
png() { ffmpeg -loglevel error -y "$@" -map_metadata -1 -fflags +bitexact; }
for n in home menu alerts alert find radar spectrum nearby drive-live saved-drive-track glossary glossary-entry settings-screen air-alert air-alert-2; do png -i build/release-portrait-$n.ppm "$out/$n.png"; done
for n in home alerts; do png -i build/release-landscape-$n.ppm "$out/$n-landscape.png"; done
png -i "$out/home.png" -i "$out/alert.png" -i "$out/find.png" -filter_complex hstack=inputs=3 "$out/sheet-1.png"
png -i "$out/radar.png" -i "$out/spectrum.png" -i "$out/drive-live.png" -filter_complex hstack=inputs=3 "$out/sheet-2.png"
png -i "$out/alerts.png" -i "$out/air-alert.png" -i "$out/air-alert-2.png" -filter_complex hstack=inputs=3 "$out/sheet-3.png"
# The film, upright for a phone: the same walk, three times the size in the middle of 1080x1920.
(cd build && ./release-preview film && tail -2 film.txt | head -1 >> film.txt)
long=$(awk '/^duration/{t+=$2} END{print t}' build/film.txt)
ffmpeg -loglevel error -y -f concat -safe 0 -i build/film.txt -t "$long" -vf "fps=30,scale=960:1440:flags=neighbor,pad=1080:1920:60:240:black" -an \
  -c:v libx264 -preset slow -crf 14 -pix_fmt yuv420p -movflags +faststart -map_metadata -1 -fflags +bitexact -flags:v +bitexact "$out/lookout-$(cat VERSION.txt)-portrait.mp4"
