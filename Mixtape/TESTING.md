# Hardware test checklist: Mixtape

Run through this on a real console before each release and note the model and firmware. Testers:
anything you can tick off, or anything that fails, is a useful report.

Console: ______ (PCH-1000 / PCH-2000 / PS TV)   Firmware: ______   Build: 0.9.2

## Without the plugin
- [ ] Installs from VitaShell and opens on Home; `ux0:data/music` is created, and music copied there is found.
- [ ] MP3, FLAC, Ogg and WAV play without stutter; M4A / AAC plays.
- [ ] Seeking works, including in a long VBR MP3.
- [ ] Album art shows (embedded and `cover.jpg`); fast scrolling through Albums stays smooth.
- [ ] Shuffle, repeat and the queue behave; the queue is kept after relaunching.
- [ ] Select turns the screen off and music keeps going; any button wakes the lock screen.
- [ ] Settings → "Keep playing outside Mixtape" says the plugin isn't running.
- [ ] Closing Mixtape leaves other apps able to open.

## With mixtapeshell
- [ ] After a reboot the setting no longer says the plugin is missing.
- [ ] With the setting on, music continues on the LiveArea, in other apps and with the screen locked, with no more than a short gap.
- [ ] Reopening Mixtape picks up at the same song and position.
- [ ] With the setting off, music stops when you leave Mixtape.
- [ ] With a theme that has background music, the plugin is still heard.
- [ ] Removing the line from `config.txt` and rebooting turns it off cleanly.

If anything fails, keep `ux0:data/Mixtape/log.txt` and open an issue.
