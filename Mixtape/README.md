# Mixtape

Mixtape is a music player for the PS Vita. Copy music to the memory card (`ux0:data/music` by default) and play it: by playlist, artist, album and song, or straight from your folders.

> **Public beta (0.9.2).** Tested on one PS Vita 2000 (PCH-2000) on firmware 3.65 with HENkaku Ensō. It hasn't been tried yet on the original Vita (PCH-1000), on PS TV or on other firmware. If you try it there, please report back, even if everything works.

## Screenshots

| | |
|---|---|
| ![Home](docs/screenshots/home.png) | ![Library](docs/screenshots/library.png) |
| ![Albums](docs/screenshots/albums.png) | ![Now Playing](docs/screenshots/now-playing.png) |

Desktop renders of the Vita interface at its native 960×544, with made-up test music, videos and games.

## Install

1. Download `Mixtape.vpk` from the release.
2. Copy it to your Vita and install it with VitaShell.
3. Put your music in `ux0:data/music/`. Mixtape creates this folder the first time it runs. Folders inside it are fine, and Mixtape reads the tags. You can pick a different folder in Settings → Library.

### Where to keep your music

Use a folder you made yourself, not the Vita's own `ux0:music`.

`ux0:music` belongs to the system's Music app. On some boots the Vita refuses that folder to homebrew, with error `0x80010001`, even for apps like Mixtape that have full access to the memory card. Then Mixtape finds no music, and on the next boot it may read the folder again. Folders you create yourself haven't been blocked. That's why `ux0:data/music` is the default, but any folder of your own works, such as `ux0:Music Library` or `ux0:data/songs`.

If your music is in `ux0:music` already, move it with VitaShell's file manager (Cut, then Paste). On the same card that's instant. Moving it over FTP doesn't work, because the Vita refuses renames out of `ux0:music`. Then choose the new folder in Settings → Library.

If you used an earlier version of Mixtape, it keeps the folder you were using. The new default only applies to new installs.

Mixtape is self-contained, and it keeps playing behind PS and with the screen off on its own. The optional plugin below only adds music that keeps playing after you close the app, for example to play a game.

## Features

- **Home**, where Mixtape opens: shelves of covers.
  - **Jump back in**: the albums, playlists and artists you started lately.
  - **Your playlists**.
  - **Recently added** albums.
- **Library**: a menu of lists.
  - **Playlists**: a folder of songs from different albums and artists (a mix you made by copying files together) is a playlist, named after the folder. So is an `.m3u` / `.m3u8` file anywhere in your music folder. Their covers are a collage of four of their albums. A folder holding one album, or one artist's songs, stays albums.
  - **Artists**: a list. An artist's page lists their songs first, then their albums.
  - **Albums**: a cover grid, sorted by artist or recently added.
  - **Songs**: every song by title.
  - **Folders**: the music folder as it is. ✕ plays a file and the rest of its folder after it; □ shuffles the folder you're in, including the folders inside it.
- Album and playlist pages have Play / Shuffle. A mix's songs don't add one-song albums to Albums or Artists.
- **Formats**:
  - MP3, FLAC, Ogg Vorbis and WAV decode in software (dr_libs, stb_vorbis);
  - M4A / AAC use the Vita's hardware decoder (SceAvPlayer).
- **Tags**: ID3v1 / v2.2–2.4, FLAC and Vorbis comments, and MP4 / iTunes atoms are read, cached in `ux0:data/Mixtape/library.tsv` and rescanned only when files change. Untagged files take their names from `Artist/Album/01 Title.mp3` folders.
- **Cover art**: art embedded in the file, or `cover` / `folder` / `front` `.jpg` / `.png` (or a lone image) in the album folder.
- **Now Playing**: seek, shuffle, repeat (off / all / one), and Up next. The Queue sheet (△) lets you jump to any track. The queue and position are kept across launches.
- **Background playback, no plugin needed**: the music keeps going when you press PS, use the Home screen or system apps (Settings, the browser ...), or turn the screen off with the power button.
  - The Vita runs one game or homebrew app at a time, so starting a game or another homebrew app closes Mixtape and the music stops. The optional plugin below keeps it going.
  - Settings → Playback → **Keep playing outside Mixtape** turns this off. Music then pauses when you leave Mixtape.
  - The system no longer puts the Vita to sleep by itself while Mixtape is open, so Mixtape does: after 10 minutes with nothing playing and no buttons pressed.
- **Screen off**: press SELECT, or tap the moon on Now Playing. The screen turns off and the music keeps going.
  - Touch is ignored while the screen is dark.
  - Any button turns it back on, straight to where you were.
- **Light on the battery**: 60 fps while you use it, 30 fps when nothing on screen moves, and nothing drawn in the background. The CPU drops from 333 to 222 MHz when idle.
- **Mini player** on every browse screen. While music plays the Vita won't go to sleep (Settings → Playback), but the screen can still dim.
- **Themes and accent colours** in Settings → Appearance.

## Controls

| | Browse | Now Playing |
|---|---|---|
| ✕ | open / play | play / pause (or the focused button) |
| △ | options: play next, add to queue, go to album / artist | queue |
| □ | shuffle all (Home, Library) / shuffle folder (Folders) | shuffle on / off |
| ○ | back / up a folder | back |
| L / R | switch tab | previous / next track |
| Start | Settings | |
| Select | screen off (keeps playing) | screen off (keeps playing) |

Touch:
- Tap anything; long press opens options.
- Grids and lists scroll with momentum. Swipe sideways to switch tabs.
- On Now Playing, tap the art to play or pause, swipe across it to change track, and drag the seek bar.
- Every hint in the bottom bar can be tapped.

## Optional: keep playing after you close Mixtape (mixtapeshell)

Mixtape plays on behind PS by itself. `mixtapeshell.suprx` is a separate, optional plugin for one more case: it runs Mixtape's player inside the Vita's system shell, so music keeps going even after you close Mixtape, including while you play a game or use another homebrew app. Games may mute it while they run. It plays MP3, FLAC and WAV.

**This one is experimental.** It loads into the system shell at every boot, and it has been tested on a single console (PCH-2000, 3.65, with a theme that has background music). Skip it if you aren't comfortable editing `config.txt`.

Install:
1. Copy `mixtapeshell.suprx` to `ur0:tai/` in VitaShell. (`ur0` isn't reachable over USB. Keep the plugin on `ur0`, not `ux0`: with a storage plugin like YAMT, a plugin loaded from `ux0` can leave apps unable to read `ux0:music`.)
2. Open `ur0:tai/config.txt` and add this line directly under `*main` (not under `*KERNEL`):
   ```
   ur0:tai/mixtapeshell.suprx
   ```
3. Reboot.
4. In Mixtape, turn on Settings → Playback → **Keep playing outside Mixtape**. The setting says whether the plugin is running.

Remove: delete the line from `ur0:tai/config.txt` (or put `#` in front of it) and reboot. You can then delete the `.suprx`.

The plugin never writes to the memory card, so it's safe to leave running while VitaShell shares the card over USB.

## Reporting a problem

`TESTING.md` is the checklist used on hardware before each release. Ticking off parts of it on your console is a useful report too.

Open an issue with:
- your model (PCH-1000, PCH-2000 or PS TV) and firmware, and whether mixtapeshell is installed;
- what you did and what happened;
- the log, `ux0:data/Mixtape/log.txt`. It's rewritten each launch, so copy it right after the problem (VitaShell's FTP server is the quickest way).

**Not yet confirmed on hardware, so reports are especially welcome:** seeking in long VBR MP3s; mixtapeshell with other themes and firmware.

## Build

Mixtape needs [Astro](https://github.com/dadcapgamer/astro) and [media-common](https://github.com/dadcapgamer/media-common) checked out beside it:

```bash
git clone https://github.com/dadcapgamer/Mixtape.git
git clone https://github.com/dadcapgamer/astro.git
git clone https://github.com/dadcapgamer/media-common.git
cd Mixtape
```

```bash
export VITASDK=$HOME/vitasdk PATH=$VITASDK/bin:$PATH
cmake -S . -B build-vita && cmake --build build-vita -j          # -> build-vita/Mixtape.vpk
cmake -S shell -B build-shell && cmake --build build-shell       # -> build-shell/mixtapeshell.suprx
```

Desktop, for iteration and screenshots (it plays audio through SDL):

```bash
cmake -S . -B build -DASTRO_DESKTOP=ON && cmake --build build -j
tools/make_test_music.sh build/music        # made-up test tones with tags and covers (needs ffmpeg)
tools/shot.sh design/shots/now.png "" MIXTAPE_SCREEN=now   # GPU screenshot; also home (any other value), list (MIXTAPE_LIST=0..3), playlist, artist, folders; MIXTAPE_TAB=1 for Library
```

The version lives in one place: `APP_VERSION` in `CMakeLists.txt`.

### How background playback works

The package's `ATTRIBUTE` is `0x88008`: Mixtape keeps running when it's not in front (`0x8`), and system suspend is off (`0x80000`), so the power button only turns the screen off. Mixtape claims the background-music port (`sceAppMgrAcquireBgmPort`) and plays through it, stops drawing while it's behind PS, and reads the system's events to know when it leaves, comes back and is closed from LiveArea. With suspend off, standby while idle is up to Mixtape (`src/bg.c`). Thanks to [disp06](https://github.com/disp06), who pointed us to his player [Vibe](https://github.com/disp06/vibe-ps-vita-music-player): it showed how to play in the background without a plugin, and his report on a PCH-1000 also found the idle CPU load and the black screen after unlocking. Mixtape's code is its own; the method follows [ABSvita](https://github.com/DarthTigerson/ABSvita) by DarthTigerson (MIT), which follows ElevenMPV-A.

### How mixtapeshell works

- While Mixtape runs, Mixtape plays its own copy of the song in step with the plugin, and the plugin keeps time silently. It can tell Mixtape is running because Mixtape keeps emptying its status pipe. When Mixtape is left or closed, the plugin is heard from the same spot within about half a second.
- The plugin asks for the background-music port the way the Music app does. If a theme's music holds it, the plugin plays through the main port, resampled to 48 kHz, and keeps asking.
- With the plugin running, Mixtape's own player uses the voice output port, so the two never compete for the background-music one, and Mixtape's copy goes quiet while you're away from it. Without the plugin, Mixtape uses the background-music port itself.
- The plugin never writes to the card: it runs all the time, including while VitaShell lends the card to a computer over USB, and two writers on one card corrupt it. Mixtape writes its commands as files; the plugin answers through a message pipe in memory (`shell/mixtapeshell_ipc.h`).
- A debug log (`ux0:data/Mixtape/shell/log.txt`) is written only if `ux0:data/Mixtape/shell/debug` exists when the plugin starts. Never leave that file there while using USB.

## Licence

MIT; see `LICENSE`. Third-party code and assets are listed in `THIRD_PARTY_NOTICES.md`.
