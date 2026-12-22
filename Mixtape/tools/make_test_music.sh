#!/bin/sh
# Makes a small library of made-up test music (tones, invented names) for the desktop build and
# screenshots:  tools/make_test_music.sh build/music
set -e
OUT="${1:-build/music}"
mkdir -p "$OUT"
T=$(mktemp -d)
cover() {   # cover <file> <lavfi pattern>
  ffmpeg -loglevel error -y -f lavfi -i "$2" -frames:v 1 "$1"
}
tone() {    # tone <out> <freq> <secs> <title> <artist> <album> <track> <year> [cover]
  out=$1; f=$2; s=$3
  if [ -n "$9" ]; then
    ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=$f:duration=$s" -i "$9" -map 0:a -map 1:v \
      -metadata title="$4" -metadata artist="$5" -metadata album="$6" -metadata track="$7" -metadata date="$8" \
      -disposition:v attached_pic -c:v mjpeg "$out"
  else
    ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=$f:duration=$s" \
      -metadata title="$4" -metadata artist="$5" -metadata album="$6" -metadata track="$7" -metadata date="$8" "$out"
  fi
}
cover "$T/c1.jpg" "gradients=s=600x600:c0=0x30518a:c1=0xd88c6a:x0=0:y0=0:x1=600:y1=600:d=1"
cover "$T/c2.jpg" "gradients=s=600x600:c0=0x5d3b78:c1=0x2f6b70:x0=600:y0=0:x1=0:y1=600:d=1"
cover "$T/c3.jpg" "gradients=s=600x600:c0=0x8c4d3d:c1=0xf2c46d:x0=0:y0=600:x1=600:y1=0:d=1"
cover "$T/c4.jpg" "gradients=s=600x600:c0=0x2f6b70:c1=0xb4e3c8:x0=300:y0=0:x1=300:y1=600:d=1"
cover "$T/c5.jpg" "gradients=s=600x600:c0=0x8b3f63:c1=0x46526d:x0=0:y0=0:x1=600:y1=300:d=1"

D="$OUT/Marisol Vey/Low Tide Hours"; mkdir -p "$D"
i=1; for t in "Harbour Lights" "Tidal Clock" "Salt on the Glass" "Ferry at Dawn" "Low Water"; do
  tone "$D/0$i $t.mp3" $((220 + i * 40)) 40 "$t" "Marisol Vey" "Low Tide Hours" $i 2021 "$T/c1.jpg"; i=$((i + 1)); done
D="$OUT/Ada Lune/Night Bus Home"; mkdir -p "$D"
i=1; for t in "Last Stop" "Sodium Glow" "Window Seat" "Rain Map"; do
  tone "$D/0$i $t.flac" $((330 + i * 30)) 35 "$t" "Ada Lune" "Night Bus Home" $i 2019 "$T/c2.jpg"; i=$((i + 1)); done
D="$OUT/Koji Ama/Paper Lanterns"; mkdir -p "$D"; cp "$T/c3.jpg" "$D/cover.jpg"
i=1; for t in "Lantern Festival" "Kite String" "Paper Cranes"; do
  tone "$D/0$i $t.ogg" $((262 + i * 50)) 30 "$t" "Koji Ama" "Paper Lanterns" $i 2018; i=$((i + 1)); done
D="$OUT/Hollis/Field Notes"; mkdir -p "$D"
i=1; for t in "Hedgerow" "Barn Owl" "Stubble Fields"; do
  tone "$D/0$i $t.wav" $((196 + i * 60)) 12 "$t" "Hollis" "Field Notes" $i 2022; i=$((i + 1)); done
D="$OUT/Junebug/Warm Static"; mkdir -p "$D"
i=1; for t in "Radio Mixtape" "Porch Light" "Cicadas"; do
  tone "$D/0$i $t.mp3" $((300 + i * 25)) 30 "$t" "Junebug" "Warm Static" $i 2020 "$T/c4.jpg"; i=$((i + 1)); done
D="$OUT/The Quiet Hours/Soft Machines"; mkdir -p "$D"
i=1; for t in "Idle Loop" "Soft Reset" "Standby"; do
  tone "$D/0$i $t.mp3" $((180 + i * 35)) 30 "$t" "The Quiet Hours" "Soft Machines" $i 2017 "$T/c5.jpg"; i=$((i + 1)); done
# untagged files: names come from the folders
D="$OUT/Loose Ends/Demos"; mkdir -p "$D"
ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=440:duration=20" -map_metadata -1 "$D/01 - first idea.mp3"
ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=494:duration=20" -map_metadata -1 "$D/02 - second_idea.mp3"
# playlists: a folder of songs from different albums, and an .m3u
D="$OUT/Mixes/Sunday Drive"; mkdir -p "$D"
cp "$OUT/Marisol Vey/Low Tide Hours/01 Harbour Lights.mp3" "$D/01 Harbour Lights.mp3"
cp "$OUT/Ada Lune/Night Bus Home/03 Window Seat.flac" "$D/02 Window Seat.flac"
cp "$OUT/Junebug/Warm Static/02 Porch Light.mp3" "$D/03 Porch Light.mp3"
cp "$OUT/The Quiet Hours/Soft Machines/01 Idle Loop.mp3" "$D/04 Idle Loop.mp3"
cp "$OUT/Koji Ama/Paper Lanterns/02 Kite String.ogg" "$D/05 Kite String.ogg"
printf '#EXTM3U\nMarisol Vey/Low Tide Hours/05 Low Water.mp3\nAda Lune/Night Bus Home/04 Rain Map.flac\nHollis/Field Notes/02 Barn Owl.wav\n' > "$OUT/Rainy Day.m3u"
rm -rf "$T"
echo "test music in $OUT"
