# Engine notes: what the code does, scene by scene

Addresses are offsets in the `BOSC.X` of the image in [disk-image.md](disk-image.md). Coverage numbers live in [PORT_COVERAGE.md](PORT_COVERAGE.md) (self-declared `@port` tags, see [tools.md](tools.md)); the checklist for finding bugs is [bug-hunting.md](bug-hunting.md). Status: everything below is ported in C; none of it has been compared against a real machine, and the C is written without being compiled in the authoring sessions ([WORKLOG.md](WORKLOG.md)).

## Boot and title scene (`src/title.c`)

Boot: 0x0000 -> main 0x96AA -> init 0xCF16 (video, clears, sprites, stars, panel, records 0xD1CA) -> title entry 0xA2E2 (counter 0xA09E = 0, scoring locked 0x7C2E = 1) -> 0xA0A0 once per frame + 0xA500 button wait.

Counter states of 0xA0A0:

- 1 and 0x348: set scroll (GVRAM X 0x2C, BG1 X 0xD4). Slide-in: each frame GVRAM scroll++ up to 0x100 and BG scroll-- to 0.
- 2: panel + scores + credits + logo.
- 0x12C and 0x474: swap to the dark XLOGO half (0xA4D0). 0x349: panel + "PUSH BUTTON TO START".
- 0x690: gameplay demo (0xA1A2: round 2 through the full round start 0x9862 including BLAST OFF!, counter held meanwhile, then the 02:xx and date greetings 0xA1B6/0xA1DA with table 0x9F82 and the system clock).
- 0x691..0xCA7: one game tick per frame (0xA204) with scoring locked (0x7C2E = 1), which also makes 0x7910 steer randomly every 16 frames with fire held; a lost ship or cleared round ends it early, a button goes straight to the level menu.
- 0xCA8: score table (plane cleared, BG1 X 0x100, song 0x110), then BG1 X counts up to 0x200 = 0 (table slides in); 0x13EC wraps to 0.

The graphic plane is a mode (normal = colour 8 + LOGO, dark = colour 0 + XLOGO, empty); 0xA298 paints it (colour 8 over 512x256, LOGO.GRD at (256,64), XLOGO.GRD at (256,320)); screen x of the logo = 256 - gx. Text records: panel 0xD201 (via 0xD1BE), credits 0x9D52, "PUSH BUTTON TO START" 0x9DAE, level menu 0x9EF8. Stars (graphic page 1) show behind every screen wherever page 0 is colour 0; `$36` advances +1 per attract slide / score-table frame (0xA12C) and -1 per intro frame (0xA6D8).

**Button (0xA300)**: song 0x10C, panel, scores, menu records 0x9EF8, cursor tile 0x101 at (3, 52+i), erase tile 0x13F. Up/down wrap over 5 entries. LEVEL 1/2/3 = round 1/17/33 (song 0x10D, score reset, 3 ships, round intro texts from the table at 0xA51E, song 0x104, 0x180 frames); ORIGINAL (song 0x10D, 0x111, 0x168 frames); MUSIC TEST MODE (0xACEC: 14 entries, text at 0xAB5F, TRAP #0 words at 0xACCC, last entry exits, stops music, restarts the title loop). Entries, wrap and cursor position were checked against 0xA2DA/0xA2D6.

**Round intro (0xA5E2..0xA6FC, 384 frames)**: the ship sprite (pattern 0x7D = CHRSUB angle 0, palette 15, x = 48 + 40*level) flies down at <= 2 px/frame and back (a5de/a5da fixed point); DRIVE.GRD is revealed two rows per frame while the plane scrolls up two rows per frame = the battleship slides down, bottom first. 0xA6C8 clears the ship angle `$3C` every intro frame; 0xA5E2 clears the counters 0xAD86/0xAD88 at the start of every intro. Sprites come from the 0x620 list (x, y with a +16 offset); patterns 0..63 are BG tiles, 64..191 CHRSPR.

**Pause (0x4BE)**: Esc or P (SDL, web) / START (PSP) toggles "PAUSE!"; logic and palette animation freeze, sound continues. While paused the hidden combo (0x4D2, BITSNS group 0xA == 0x1C; F3+F4+F5 on SDL/web, L+R on PSP, held) draws the message records 0x464 (BG rows 3..5) and sends TRAP #0 0x0108 every frame; unpausing redraws only the PAUSE! line, so the message stays in the BG map, as in the original.

**Score (`src/score.c`)**: 7 digits, units of 10, the panel prints a fixed 0; the hi-score starts from 0x7C32 (20000). Digit tile = 0x610 + d, leading zeros blank. 0x7CB2 ends with `bra 0x7C74` (panel redraw) on every path, so `score_add` redraws through the scores hook.

**Input**: up/down/fire edges (0xA500). The original's reader at 0x773E takes the joystick port byte (JOYGET: directions, fire = 0x60) plus the keyboard (BITSNS groups 8, 9, 0xA, 6): keypad 7/8/9 up, 1/2/3 down, 7/4/1 left, 9/6/3 right, Space/HELP/XF1/XF2 fire, Esc (group 0 bit 1, 0x4B2) pause.

## Round setup (`src/game.c`)

`game_begin` / `game_frame` follow 0x96AA..0x9858. Round start 0x9862 = `round_world` (clear, bases, scatter) + `round_screen` (panel, counters, 0xA8E0, 0x0A22, 0x6F8E, difficulty), then `BLAST OFF!` for 0x29 frames. The sequence order (scatter before 0x8870 / difficulty) matters because the world scatter reads the program image the other routines write into.

Difficulty step (0x95B4): ORIGINAL mode = min(50, 4 + 8*(r/6) + 3*(r%6)) with r = round, where the round remainder is added **twice** as the original does (0x98F6/0x98F8; it was added three times once); LEVEL modes = ((level & 0x30)*1.5 + 3*(level & 15))/2. Twelve variables derive from it by clamped linear formulas (spawn/shot timers, speeds); they are named by address (0x7E76..0x8C20 checked).

Further flow: extra ship when the 1UP digit 0x7C48 hits 5/0 (0x96E6); ship lost (respawn without a new map); round clear (next round; a 16-round intro; ORIGINAL ends at round 99); game over (0x97AA..0x9858, split at 0x97CC); the TIME_5 continue screen (a button restarts the same round with a cleared score, otherwise back to the title). `title.c` supplies the front-end services through `GameHooks`. The star field (0xD176, 600 stars from the relocated image at start-up) is `world_stars()`; the sprite clear (0xD156) is the `sprites_clear` hook. `GAME_TICK_READY` (`game.h`) is 1: the frame tick 0x9AC8 is complete.

Not ported: the keyboard-only parts of the tick (debug key 0x9BBC, shift flag 0xA794). Dead code in the original: 0x85A2 (stamps a 4x4 picture into the map) is never called, so it is not ported.

## World map (`src/world.c`)

128x192 bytes of CHRGRP tile numbers (0 = space), cleared by 0x6ED8 and filled by 0x6EEE: 48x32 blocks of 4x4 tiles. Two words of the code image at 0x7000.. (rotating accumulator) pick a 2x2 piece from the table at 0x6E98 (8 pieces, tiles 0x10..0x1F) and a density test (limit 0x400 + 32*level, max 0x800).

**The original reads its own relocated code as random data, and so does the engine**: `world_init` applies the `BOSC.X` relocation table to a copy of the text at `WORLD_LOAD_BASE` (default 0x00010100; the program image is also the game's memory, so the game variables that sit in 0x7000..0x8800 and the base records (0x74B4, 0x7392..0x74A2) are part of the random source and are written there in the original's order by `game.c`). The original's value depends on what Human68k has resident, so this is the one free parameter. Because of this the disk image must match byte for byte.

Base placement 0x74B4: layout tables, base records, 8x8 base pictures in the map. Start state 0x6F8E sets `0x75EC = 0x200` (a data word at 0x6F8C hid it from the linear disassembly; without it the ship spawned at x = 0 outside the cleared start area).

## Player, scroll and shots (`src/player.c`)

0x7910 (ship control, ship sprite, ship-vs-map, death animation 0x80 frames, shot spawn/move), 0x7602 (scroll with the direction vector 0x75FA/0x75FC and speed 0x7600, parallax 0x75E4/0x75E8, graphic scroll registers 0x30..0x36, blinking radar marker), 0x7046 (refresh bookkeeping 0x7042/0x7044 only; the tile blits belong to the renderers), the map hit tests (0x717C, 0x715A, 0x71BC, 0x7288, 0x7298, 0x72D0, 0x7BAA, 0x78DE; asteroid pieces removed and scored from the tables at 0x726C/0x727A) and the RNG 0x90CC (the joystick port byte is the pad state). `game_tick` (0x9AC8) calls them; the end-of-round tests (0x9B32..0x9BE8) are in.

## Bases, enemy shots, popups (`src/base.c`)

0x80BE walks the 8 base records at 0x7392 (stride 0x22): pulse timers 0x7E66/0x7E68 -> 0x3A (how hard the core must be hit), radar dot (0x7716), world-to-screen wrap, ship ramming the base (0x75E0), core sprite, six cannons per base (hit test 0x7BAA, flash, fire timer 0x7E78, aim angle via 0x85E0 and the direction-slot table at 0x7EBA/0x7F1A, recharge when off screen), core destruction (0x83A4: 0xB4 bonus timer, popup + points, base picture removed from the map, four debris explosions) and the destroyed-base counter 0x7E6E. Also: enemy shots 0x0B26, score popups 0x8028 / 0x8070, aim angle 0x85E0.

## Enemies (`src/enemy.c`)

Director 0x8C50: round counter text 0x8C18, alert state 0x8C2C (0 normal, 1 condition yellow, 2 red wait, 3 attack wave, 4 formation attack), spawn timers 0x8C26/0x8C28 (0x8DDC), spawn position/aim (0x8E34, table 0x869C); it ends in the fighter update 0x891E (16 fighters at 0x8768: 8 types, heading turn toward / away from the ship, speed table 0x871C, kill scores 0x865C, area-exit rules, type 7 turning into type 8; handlers 0x8972/0x899A/0x89BA/0x89EC/0x8A26 via the jump table 0x88F2). Formation attack 0x9230 (start) / 0x9338 (flagship + 4 escorts, radar dot, hit tests, bonus). Enemy shots 0x0ACC (spawn) / 0x0A84 (hit); only the base cannons (0x832A) call 0x0ACC, fighters never shoot, as in the original. Explosions 0x0D22 / 0x0CFA / 0x0D0E (spawn), 0x0BA6 / 0x0C12 (draw: 1 and 4 sprites); hit tests 0x0CAA / 0x0CB0 / 0xA8A0; vector table 0x8648 from `RDATA.DAT` (never loaded once: all enemy velocities were 0); blink text 0x8FAA / 0x9020 (the pointers from the 0x8E62/0x8E76 tables are relocated pointers: `world_ptr()`).

Drifting objects 0xAA2A (spawn 0xAA76 / 0xA8FE just outside a screen edge, only rounds with 0xA796 set; move 0xA92E: heading swap on touch, bounce off solid tiles, absorb shots).

## Playfield (`PLANE_GAME`, all renderers)

Original: the map lives in a 64x64-tile ring on graphic page 0, blitted by 0x6E44 (CHRGRP tile, 8x8 8bpp) and refreshed at the scroll edge by 0x7046 -> 0x710C (a row of 32 tiles) / 0x7130 (a column of 32); the first screen is drawn by the 0x7020 loop; page 1 holds the star field (`$34/$36` scroll). Engine: no ring; the map (`world_map()`) is read directly: screen pixel (x, y) shows world pixel (0x75EC - 0x58 + x, 0x75F0 - 0x78 + y), wrapping at 1024 x 1536 (the same relation as scroll regs `$30/$32` = pos - 0x58 / - 0x78). Colour 0 of the map is transparent, the star page shows through (assumed page priority). Not modelled: the ring's stale tiles at the very edge of the refresh window (top 2 tile rows). The panel BG covers the right 64 px as in the original.

## Sprite pattern reload (vblank 0x5E6 / 0x614)

Every frame pattern 0x7D = `CHRSUB.DAT + $3C*128` (ship angle) and 0x7E/0x7F = `CHRSUB.DAT + 0x400 + $3A*256` (base pulse). `TitleState.pat_gen` tells the renderers.

## New hi-score screen (0x7DE2)

At game over with the 0x7C30 flag set, after the jingle (0x107, ORIGINAL 0x112): text records 0x7D7E, the hi-score in 2x2 big digits (tile quads at 0x7D2E) on BG rows 16-17 from column 4 (one tile right per leading zero), 1500 frames (ORIGINAL 360) or a button, BG scroll word 0x36 advancing one line per frame; then 0x97CC (music stop, continue screen). There is no name entry in the original.

## End of a set (0xBC70)

After rounds 16/32/48 (LEVEL modes; 0x95B4 = round >> 4): graphic scroll `$30 = 0` / `$32 = 0x100`, BG1 X `$38 = 0x100` (the results text page slides in while `$38` wraps to 0), panel / scores / lives / round, text records from the pointer table 0xAD8A[set], continues 0xAD86 and ships lost 0xAD88 as 3-digit big numbers (0xBE34) at BG rows 45/50 col 9, song 0x106. 0x709 frames: the stars scroll down (`$36 - 1`); during frames 0x528..0 (at most 0x301 of them) three ships (pattern 0x7D, palette 15) climb from y = 0x29D at x 0x30/0x58/0x80 while DRIVE.GRD is streamed one row per frame into graphic page 0 just below the window (`$32 + 1`), so the battleship rises through the screen; then the rows are cleared again. After set 3: song 0x100, 0x65 frames, PLANET.GRD (48x48 8bpp) at page (32, 88), song 0x10A, then the ending texts: records from the pointer list 0xAF20, each slid in by 256 px of BG1 X and held for the frame count from 0xAF38 (0 = last, not slid); then game over. Page 0 is not materialised: `game_eos()` / `EosView` (rows / cleared rows / planet) is drawn by all renderers (`PLANE_EOS`).

## Checked against the disassembly

Vblank handler 0x4BE..0x612 (scroll registers, palette animation `$3E`/PALETST -> graphic 0xF0.., colour-1 copy, sprite list copy with hide-fill to 128, CHRSUB pattern reload, sprite add 0x620, pause + key combo 0x4D2) was compared instruction by instruction; the key-combo message/song was missing and was added. The write-set diff ([tools.md](tools.md)) was worked through for its sections A and B.
