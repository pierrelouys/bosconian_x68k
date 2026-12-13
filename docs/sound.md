# Sound

The original calls its resident driver (`orig/BOSMUS.R`, see [disk-image.md](disk-image.md)) through `TRAP #0` with a command in D0.W. The engine ports the driver (`src/music.c`, offsets in comments) and replaces the hardware under it (`src/audio.c` timers, mixer and ADPCM; `src/opm.c` YM2151). `music.DAT`, `efect.DAT`, `ADPCM.DAT`, `pcmef.dat` are read from the disk image at start.

| D0.W | Action |
|---|---|
| `0000` / `00xx` | reset driver / read and clear the song-end flag (returns 0xFF if it was set) |
| `01nn` | song nn (1..26), `0100` = stop |
| `02nn` | effect nn (1..15) on FM channels 6 and 7, `0200` = stop music |
| `03nn` | ADPCM effect nn from `pcmef.dat` (0..17), 15625 Hz, lower number = higher priority |

- Tracks: 8 FM + 1 ADPCM drum track (music), 2 effect tracks that borrow channels 6/7 and give them back. Per tick and track: sequencer (0x578), pitch bend + two modulators (0x4E0), key-on / pitch output (0x430).
- Timing: music runs on YM2151 timer B (tempo byte -> CLKB, one tick = 1024 x (256 - CLKB) clocks at 4 MHz), effects on timer A (64 x (1024 - CLKA) clocks). Effects tick first when both are due. `audio.c` counts both in output samples, so tempo does not depend on the frame rate.
- ADPCM: MSM6258, **low nibble first**; driver rate code 0..4 = 3906, 5208, 7812, 10416, 15625 Hz (the drum track uses its volume value as the rate code). Pan 1 = left, 2 = right, 3 = both. One voice: an effect blocks drum hits until it ends. All samples are decoded once at load (the decoder restarts for every sample).
- YM2151 model: 44.1 kHz stereo, integer at run time, not cycle exact. The FM/ADPCM balance (ADPCM at half scale) was chosen, not measured. The PSP uses a VFPU float core ([architecture.md](architecture.md)).
- Threads: the game thread queues calls with `audio_trap0`; the audio thread (SDL callback, PSP thread at priority 0x12; SDL 1024 / PSP 256 frames) runs them, the driver and the synth. In the browser both run on the main thread: `bos_audio_mix` is called from the page's audio callback. `audio_thread=` in `perf.log` is its cost per video frame, beside the frame total.
- Title screen: silent until a button is pressed, which plays song 12 (`TRAP #0 010C`), as in the original.
- Sound test: use the original's MUSIC TEST MODE (last entry of the title menu). `src/soundtest.c` is still built but no longer called.

## Checking the C driver against the model (songs only)

```
./bosconian.exe --trace 12 2000 > c.txt
python3 tools/music_dump.py 12 2000 > py.txt
diff --strip-trailing-cr c.txt py.txt
```

Both log notes, register writes and drum events per timer tick, so the first differing line is where to look. `music_dump.py` needs `data/orig_x68k/` (`tools/convert_assets.py` creates it); it also takes `--effect N` and `--all`.

## Sound data formats

| File | Format |
|---|---|
| `ADPCM.DAT`, `pcmef.dat` | header `Sampling data for Music driver Version 2.00\r\n\x1a`, 96 slots x 8 bytes at 0x2E: `u32 offset, u8 0, u8 name_len, u16 data_len`. At the offset: ASCII name (e.g. `b:crash1.2`), then raw MSM6258 ADPCM, low nibble first (the other order leaves a large DC offset). The last entry of each file is truncated by 92 bytes. The sample rate is not stored: the driver sets it per playback (the name suffixes `.1`..`.7`, `e12`..`e19` are not used). Study WAVs in `assets/audio` are all written at 15625 Hz |
| `music.DAT`, `efect.DAT` | back-to-back blocks (26 songs / 15 effects, consuming the files exactly). Block = `u16 size, u16 0x000C, u16 voice-table offset, u16 8, 0, 0`, then 9 `u16` track offsets at +0x0C (8 FM + 1 ADPCM), track bytecode (< 0x80 rest, 0x80-0xDF note + duration, 0xE0-0xFF commands, see `command()` in `src/music.c`), FM voice table (id byte + 38 bytes of YM2151 parameters) |

## Open

The driver, the synth, the FM/ADPCM balance and the PSP CPU cost are verified only by reading and by the `perf.log` figures the owner sent; nothing here has been compared against a real X68000 recording.
