# Running and diagnosis

To change what the game does, see [HOOKS.md](HOOKS.md). To find the code
and data behind something in the game, see
[FINDING-THINGS.md](FINDING-THINGS.md).

## Launchers

On Windows, double-click `Rogue Galaxy.exe`, which the build puts in the
repository's folder: it starts the built game on `disc/SCUS_974.90`, writes
the game's log to `build/last-run.log` (the run before survives as
`build/last-run.prev.log`) and opens no terminal; a game that ends with an
error shows the log's last lines in a message box. While the game is not
built it offers to run `Install.bat` instead (the installer builds it
first, as soon as the compiler is downloaded), and while `Install.bat` or
`Update.bat` runs in the folder it says so and starts nothing. `debug\RogueGalaxy.bat`
does the same in a terminal, which it keeps open until the game closes. The
log still goes to `build/last-run.log`, not to the terminal: to follow it as
it is written, run `Get-Content -Wait build\last-run.log` in a second one.
On an error the terminal shows the log's last lines. The build copies the FFmpeg and clang
runtime DLLs next to `roguegalaxy.exe`, so it needs nothing on PATH. To set
any of the variables below, set them in Windows (they reach the game through
either launcher), add a `set` line to the batch file (it has examples), or set
them in the terminal before running it. Both launchers also set
`VK_LOADER_LAYERS_DISABLE=~implicit~`, which keeps other programs' Vulkan
layers (OBS's capture hook, ReShade, the Steam, GOG and Epic overlays) out
of the game's process; set it yourself when running from a terminal.
`Rogue Galaxy.exe` leaves it unset under Wine or Proton, where it would
reach the host's loader and keep out the layers the picture needs there.
Both launchers also set `DQ8_GFX_STATS_EVERY=60` unless it is set already:
a `[gfx]` line a second in `build/last-run.log` (the worker's share of the
wall is "backend", the VIF1 thread's is the "vif1 busy" line, the game
thread's load the "ee-dispatches" per frame).
On Linux, `./rogue-galaxy.sh` is the launcher: the same log files,
`DQ8_GFX_STATS_EVERY=60` unless it is set, and the Vulkan layers left
alone (gamescope's and Steam's overlay are among them). Variables set in
the shell before it reach the game. The `debug\` launchers are Windows
only, as are the profiler, the hardware watch and the stall report's host
stacks.
The launchers in `debug\` are for diagnosis, not for playing.
`debug\RogueGalaxy-profile.bat` runs the same game with the profiler ready
(Windows only): each F9 samples every thread for the next 20 seconds
(`RG_PROFILE_ON_MARK=1`, into `build/run/play-profile-1.prof`, `-2`, ...,
numbered on from the files already there), so a profile holds the moment
the player marked; report it with `tools/profile/report.py` against
`build/run/exe-profile.exe`, the copy of the build it was recorded with,
which the launcher makes at each start (a report of an older session's
profile needs that session's build). `RG_PROFILE_BEFORE` makes the windows
reach back before the F9 (`debug\RogueGalaxy-hitches.bat`, below); without
`RG_PROFILE_ON_MARK` the window is fixed (`RG_PROFILE_START`,
`RG_PROFILE_SECONDS`). F9 also writes a `[mark]` line with the seconds
since launch (any launcher), so pressing it when a drop is felt puts the
drop next to the `[gfx]` lines of that moment. F10 writes the stall
watchdog's report at once (the guest
threads and what each waits on, the semaphores' counts, the host
stacks), for a freeze the watchdog does not see by itself because the
screen keeps flipping; the watchdog also reports on its own when the
game has flipped no frame for 15 s, or its main thread "has not moved"
for 15 s while the game flips (a wait in one place, with no flip of its
own; both times are `RG_STALL_SECONDS`), and the runtime logs a `[ee]` line
when a guest thread ends with pc 0 or the main thread exits. A frozen
process can be dumped with `tools\hang\dumpmem.ps1` (its guest RAM and
thread contexts) and a thread's call chain read from the dump with
`python tools/hang/stackwalk.py DUMPDIR SP RA --exe build/game/src/roguegalaxy.exe`
(the build that froze; the script runs `llvm-nm`, from the toolchain's
`bin`, so that folder must be on PATH). The pc these give is the last one
the generated code stored: with `lean_pc` on (`config/SCUS_974.90/recomp/main.toml`,
the default) arithmetic stores none, so a thread spinning in a loop of it
shows the loop's last load, store, branch or call, not the exact
instruction. To hunt a hang to its instruction, set `lean_pc = false` and
rebuild (`python setup.py recompile`, then `python setup.py build`; it
recompiles all game code).

`debug\RogueGalaxy-hitches.bat` is the profile launcher with a stats line every 10 frames, for short hitches: each line also gives the longest frame of its interval (the longest gap between two presents), the longest the main thread was held up ("main stall"), the GPU pipelines created in it and what creating them cost (a first-time state compiles one), and the VU1 pairs that ran on the interpreter (a program the build lacks; the session records it into `build/vu1-profile`, see VU1 programs in [BUILDING.md](BUILDING.md)). Its profiler samples all the time (`RG_PROFILE_BEFORE=10`; about 9% of the VIF1 thread's time at the boss gate, so it is for hunting hitches, not for playing): it writes a profile by itself at a hitch nobody marked (`RG_PROFILE_AUTO_MS=50`: a frame of 50 ms or more and three times the usual, or the frame rate halved for a few frames), of the hitch and half a second either side, up to 30 a session, and the log says so in a `[profile] window N: a hitch` line; an F9 window holds the 10 seconds before the press and the 5 after. Press F9 at each hitch felt, then read the lines around the `[mark]` (`python tools/bench/hitches.py build/last-run.log`, one row per interval); a profile window still open when the game is closed is cut short and written.

`debug\RogueGalaxy-capture.bat` sets `RG_GS_CAPTURE` to `build\captures`:
F7 then logs the next frame, for a picture that looks wrong. It runs
through the GS emulation, the only path with those files to write, whatever
the menu's "Native renderer" says.
Things drawn through what is in front of them can be lost depth: any
launcher's log then has `depth lost N, tested after M` on the stats line,
and the first few of those get a `[gfx] depth lost, then tested` line
(see "Depth losses" in [the backend's README](../thirdparty/dq8-gfx/README.md)).
`debug\RogueGalaxy-collect.bat` sets `RG_TEXTURE_DUMP` to
`textures\collected`, for making a texture pack
([TEXTURE_PACKS.md](TEXTURE_PACKS.md)).

## Variables

They come in four groups: the menu's options for one run, the tools for
diagnosis, the renderer's internals, and the install scripts.

### Player options

Most of these set an option of the F1 menu for one run, without saving it.

| Variable | Effect |
|---|---|
| `RG_SETTINGS_FILE=path` | The menu's settings file (default `settings.ini` in `%APPDATA%\RogueGalaxy\Recompiled` on Windows, `~/.local/share/RogueGalaxy/Recompiled` on Linux) |
| `RG_GS_SCALE=N` | GPU internal resolution multiplier for this run (the menu's saved setting otherwise, default 2; 1 on a Steam Deck's first run) |
| `RG_WINDOWED=1` | On a Steam Deck, the window as saved; otherwise the game starts in fullscreen there, in game mode or desktop mode (`src/graphics.cpp`, `onSteamDeck`) |
| `RG_SHOW_FPS=1` | The menu's frame-rate counter on from the start (in the window title when the runtime presents) |
| `RG_PRESENT_MODE=vsync\|immediate` | Present mode for this run (the menu's setting otherwise, default mailbox) |
| `RG_FPS=60` | The 60 fps mode for this run whatever the menu's 60 frames per second says (on by default; `RG_FPS=30`, or any other value, the game's own 30): the game flips every vblank and the scene's step follows the measured frame time (half at 60, whole at 30), so it plays at its normal speed at whatever rate the host reaches (movies, the loading screen and the Factory keep 30); `RG_TIME_SCALE=fixed` keeps half steps whatever the frame time (whole ones where the game keeps 30), `RG_TIME_TRACE=1` logs the frame times and the play clock, `RG_STEP_FIXES=0` leaves the systems that count frames (play clock, minimap, NPCs, projectiles, gravity and the jump's flight, movie fades) as the game has them, or a comma list of `clock`, `movie`, `npc`, `judge`, `gravity`, `event`, `menu`, `ai`, `texture`, `camera`, `factory`, `fade` picks which take the step (`event`: the scripts, the event player and the message windows count frames, so they run on the frames that complete a whole step, and at once when a button is pressed; the field modes that hold the scale for a scripted sequence, chests, talks and warps, take the half steps too; `menu`: the field's menus and HUD windows, the battle results among them, the chests' opening and the doors' orange triangles count frames as well and run on the same frames; `ai`: the characters' AI, enemies' and allies', counts its timers in frames and moves them by a step a run, so it runs on those frames too, each move shared with the next frame; `texture`: the texture animations, most of them stepped a whole frame a draw, take the frame's share, and the layers the data holds still stay still; `camera`: the camera's turn by the right stick (by both sticks in the first-person view), a frame's worth each frame, takes the frame's share, and so does the free camera's move; `factory`: the Factory's floor, menus and camera all count frames, so the Factory flips at 30 as the movies do; `fade`: the screen's fades to and from black, and the battle's dissolve, move a frame's worth each frame, so they move as far as the logic frames do, the frame's share, in pace with the scripts that wait them out) |
| `RG_EE_BUDGET=0` | In the 60 fps mode, charge every frame its full EE cycles. By default a frame flipped after one vblank where the game asked for two is charged half of them, so it may do the work the game plans for two vblanks without the scheduler putting it to sleep part way, and its time is measured from flip to flip, the EE clock caught up with the host's when it is late (`frameBudget` and `afterEndFrame`, `src/scene_timing.cpp`) |
| `RG_TIME_SCALE=game` | Let the game take bigger logic steps after frames the host was too slow for, as on the console (off by default: slow frames play in slow motion, as in an emulator) |
| `RG_MUTE=1` | No sound output (the IOP still runs) |
| `RG_PRIORITY=above\|normal` | On Windows the game runs a step above other programs (AboveNormal) while its window has the focus and at Normal otherwise, so a busy processor does not take its frames (`src/process_priority.cpp`); a hidden window (`DQ8_GFX_HIDDEN_WINDOW`, the bench scripts) never has the focus. `above` keeps AboveNormal whatever the focus, for a scripted run under load; `normal` leaves the priority alone. A game started at another class, or changed from outside while it runs, is left as it is |
| `RG_WIDESCREEN=1` | The game drawn for a wide screen of the window's shape (the menu's "Widescreen"; `src/widescreen.cpp`) |
| `RG_MINIMAP_SIZE=N`, `RG_COMPASS_SIZE=N` | The field's minimap and compass, percent of the game's size, 50 to 100 (the menu's "Minimap size" and "Compass size"; `src/hud_size.h`) |
| `RG_BUTTONS=xbox` | The game's text (and above 1x the menus' pictures) shows an Xbox controller's buttons whatever is connected (`src/button_glyphs.h`; the menu's "Button icons" follows the controller in use); `=deck` a Steam Deck's (A, B, X, Y with L1, R1, L2, R2), `=keys` the default keys' and mouse buttons'; `RG_GAIJI_DUMP=FILE` writes the picture of special characters they are drawn in (gaiji2.img) as loaded |
| `RG_BUTTON_DRAWINGS=0` | Above 1x, the button icons stay the console's pixels enlarged instead of drawn at the internal resolution (`src/button_drawings.h`); `RG_BUTTON_DRAWINGS_TRACE=1` logs every region of the buttons' picture the renderer asks about, and what came of it, and every piece of a menu's picture with buttons in it (`src/button_places.inc`) |
| `RG_SKIP_OPENING=1` | The logos at boot give way to the title screen (the menu's "Skip the opening") |
| `RG_FIELD_OF_VIEW=N` | The camera's field of view in the field and in battle, degrees across a 4:3 picture (the menu's "Field of view"; the game's is 52) |
| `RG_CAMERA_DISTANCE=N` | The camera's distance from the party, percent of the game's (the menu's "Camera distance") |
| `RG_FASTER_CAMERA=1` | The right stick turns the camera twice as fast (the menu's "Faster camera rotation") |
| `RG_MOUSE_CAMERA=1` | The mouse turns and tilts the camera (the menu's "Mouse camera", `src/mouse_camera.h`) |
| `RG_MOUSE_SENSITIVITY=N` | The mouse camera's sensitivity, 25 to 400 percent or 0.25 to 4 (the menu's "Mouse sensitivity") |
| `RG_MOUSE_INVERT=1` | Moving the mouse up looks down (the menu's "Invert mouse up and down") |
| `RG_DRAW_DISTANCE=N` | How far the scenery and objects are drawn, percent of the game's (the menu's "Draw distance") |
| `RG_ENCOUNTER_RATE=N` | Random battles, percent of the game's rate; 0 turns them off (the menu's "Encounter rate") |
| `RG_CHALLENGE_CHANCE=N` | The chance that a random battle comes with a Challenge, percent of the game's (the menu's "Challenge chance", `src/battle_rates.h`) |
| `RG_CHALLENGES_ANY_LEVEL=1` | Challenges keep coming when the party's level is above the area's; `0` off (the menu's "Challenges at any level", `src/battle_rates.h`) |
| `RG_BATTLE_EXPERIENCE=N` | A won battle's experience, percent of the game's (the menu's "Experience from battles") |
| `RG_BATTLE_MONEY=N` | The defeated enemies' money, percent of the game's (the menu's "Money from battles") |
| `RG_ITEM_DROPS=N` | The chance of each item defeated enemies leave, percent of the game's (the menu's "Item drops") |
| `RG_WEAPON_GROWTH=N` | What a won battle adds to each weapon's gauge and then attributes, percent of the game's 1, in whole steps (the menu's "Weapon growth") |
| `RG_SHOP_PRICES=N` | What shops ask for their items, percent of the game's (the menu's "Shop prices") |
| `RG_ACTION_GAUGE=N` | How fast the party's action gauge fills, percent of the game's (the menu's "Action gauge speed") |
| `RG_INSECTS_NEVER_ESCAPE=1` | Every insect that comes to a trap is caught; `0` off (the menu's "Insects never escape", `src/battle_rates.h`) |
| `RG_DIRECTOR_CUT_BALANCE=1` | The Japanese Director's Cut's battle balance, from the tables in `disc/JA/balance`; `0` turns it off whatever the menu says (the menu's "Director's Cut balance"; `src/dc_balance.h`). Logs `[rg] Director's Cut balance: <table>` the first time it replaces each |
| `RG_DIRECTOR_CUT_ENEMIES=1` | The same release's enemy files and AI scripts, from `files.idx`/`files.dat` there, and CATCH; `0` off (the menu's "Director's Cut enemy behavior"). Logs `[rg] Director's Cut: <file>` the first time it serves each |
| `RG_DIRECTOR_CUT_PARTY_AI=1` | The same release's party AI scripts (`chara\spt\c001.stb` to `c009`); `0` off (the menu's "Director's Cut party AI"), logged the same way |
| `RG_FREE_CAMERA=1` | Starts with the free camera on (the menu's "Free camera"; `src/free_camera.h`) |
| `RG_INSTANT_TEXT=1` | Text in the message windows a page at a time (the menu's "Instant text"; `src/instant_text.h`) |
| `RG_TYPEFACE_LETTERS=1` | The game's Latin letters drawn from the typeface above 1x; `0` off whatever the menu says (the menu's "Typeface letters"; `src/typeface_letters.h`) |
| `RG_INSTANT_RECAP=1` | The loading screen's story so far appears whole at once, then Press X (the menu's "Quick loading recap") |
| `RG_VOICE_LANG=JA` | Voices (and the movies that differ) from `disc/JA`, whatever the menu's "Undub (Japanese voices)" says; any language of the game's table works for the voice token (`src/voice_language.h`). Logs `[rg] voice <path>` for each voice asked |
| `RG_TEXT_LANG=FR` | The text in that language (FR, DE, ES, IT; EN for the game's), whatever the menu's "Text" says; needs `disc/EU/<LANG>.idx` from `setup.py extract-european` (`src/text_language.h`). Logs `[rg] text in FR`, and `[rg] in English: <path>` for a file the language has none of |
| `RG_TEXT_TRACE=1` | With a European text language: logs each archive lookup and each file served from `disc/EU/<LANG>.DAT` |
| `RG_MAP_CHESTS=1` | The chests not yet opened on the maps before a planet is complete (the menu's "Chests on the map"; `src/map_chests.h`) |
| `RG_FULL_BAG_TO_STORAGE=1` | An item the bag has no room for goes to the transporter's item storage (the menu's "Full bag to storage"; `src/inventory.h`) |
| `RG_STACK_LIMIT_99=1` | Every item that stacks can be carried up to 99 in the bag (the menu's "Item limit 99"; `src/inventory.h`) |
| `RG_BIGGER_BAG=1` | The bag has a seventh page, 280 spaces, from the start (the menu's "Seventh bag page"; `0` turns it off; `src/inventory.h`) |
| `RG_NATIVE_RENDERER=0` | The GS emulation for this run, whatever the menu's "Native renderer" says (`1` turns the native renderer on; `src/native_renderer.h`, [NATIVE-RENDERER.md](NATIVE-RENDERER.md)): on by default. Unset, the variables that record the GS emulation or the VU1 interpreter (`RG_GS_FRAMELOG`, `RG_GS_CAPTURE`, `RG_GS_CENSUS`, `RG_GS_SKIP`, `RG_VU1_REPLAY`, `RG_VU1_CAPTURE`) take the GS emulation for the run, since they miss what the native renderer does instead (`[rg] native renderer off for this run` in the log); with `1` they record only what still reaches the GS emulation or the interpreter. On, the native pipeline draws the game (`RG_NATIVE_PIPELINE=0` keeps the GS), `RG_VU1_NATIVE` defaults to `gpu` and `RG_VU0_NATIVE` to on; each variable still overrides it. A GPU that cannot run the pipeline (asked at the start) gets the GS emulation instead, with `[rg] native renderer: this GPU cannot run it` in the log. `tools/bench/walk.sh`, `tools/vu1/oracle/capture.sh` and `tools/typeface/word_loop.py` set it to `0`, the other scripts in `tools/vu1/oracle/` to `1`, unless it is set. Logs `[rg] native renderer on` |
| `RG_NATIVE_PIPELINE=0` | With the native renderer on, keeps the GS emulation drawing the meshes, without the native pipeline ([NATIVE-PIPELINE.md](NATIVE-PIPELINE.md), `thirdparty/dq8-gfx/src/gfx/native`), which by default presents its own scene in place of the GS display. The pipeline draws the whole frame (the 3D meshes with their textures, the effects, the 2D, the per-object composites) and answers the game's colour and depth reads; nothing reaches the GS, whose calls a tripwire logs and drops (`RG_NATIVE_GS`). A mesh into a buffer the game never named is dropped (a target miss). Known limits in [NATIVE-PIPELINE.md](NATIVE-PIPELINE.md). Screenshots capture the native scene. Logs `[native-pipeline] on`; with `DQ8_GFX_STATS_EVERY`, a `[native-pipeline]` line (records by kind, R1-R5) and a `[native-producer]` line (textures, palettes, targets and meshes made, and why not) |
| `RG_NATIVE_PRESENT_TICK=1` | Under the native pipeline, shows a flip only at a guest vsync tick: a flip that lands just after a tick waits for the next one, and is replaced there, unseen, when a newer flip has landed meanwhile. By default a flip is shown at the presenter's first pass after it lands |
| `RG_NATIVE_<EFFECT>=0`, `RG_NATIVE_2D=0`, `RG_NATIVE_ABSORB=0`, `RG_NATIVE_UPLOAD_CHECK=0`, the other `RG_NATIVE_*`, `RG_DEBUG_COLOR_FILTER`, `RG_COMPOSITE_TRACE` | Under the native pipeline: turn one of its parts off or back to its old way, or log and dump what it makes, for comparing ([NATIVE-PIPELINE.md](NATIVE-PIPELINE.md); the code by each `getenv` in `src/native_*.cpp`, `src/vif1_thread.cpp` and `thirdparty/dq8-gfx/src/gfx/native/` says what it does) |
| `RG_TEX_HOLES=0` | Under the native pipeline: copy each VIF1 list whole. By default the pixels of a texture level over 16 KiB the producer made a record of are left out of the list's copy (a hole), since the VIF1 thread withholds them from the GS unread; anything that would read a hole is filled from guest RAM first, counted. Off with `RG_VU1_CAPTURE` and `RG_NATIVE_UPLOAD_CHECK=all`. `check` makes and counts the holes but still copies the bytes, `poison` fills them with a pattern and counts readers that meet it, `fill` fills every hole as it is read. The `[native-producer]` line's `holes:` part counts them; its filled, checked, as-packets and never-delivered bytes must be 0 (`src/vif1_thread.cpp`) |
| `RG_NATIVE_TEXTURE_REUSE=0` | Under the native pipeline: hash every texture level in full at every upload. By default a level over 16 KiB uploaded frame after frame has one of its 8 row slices hashed a call, and its last full hash is kept while the slice matches; levels not seen in the flip before, levels a disc read, a frame capture or the button icons wrote, and every 31st call are hashed in full, and so are the next 30 calls after a change. `verify` also hashes each kept level in full and uses that (nothing changes on screen); the `[native-producer]` line's `verify: reused but changed` must stay 0. `RG_SELFTEST=texreuse` checks it (`src/native_producer.cpp`) |
| `RG_NATIVE_2D_CHECK=1` | Under the native pipeline: each packet that only writes registers, whose writes go straight to the draw state, is also taken through the 2D converter used for it before, and the writes and the state the converter keeps are compared bit for bit (nothing changes on screen); the `[native2d] register check: N packets, differ M` line must keep M at 0, and the first differences are logged. `RG_SELFTEST=registers` checks the same on random packets (`src/native_2d.cpp`) |
| `RG_NATIVE_VERTEX_CHECK=1` | Under the native pipeline: each VU1 mesh draw's vertices are also made by the copy used before they were written once, in the GPU's layout, and compared bit for bit, and its triangles, which are judged (culled, cut) four at a time, are also chosen by the one-at-a-time code used before and compared (nothing changes on screen); the `[native-producer]` line's `vertex check: ... draws that differ` must stay 0, and the first differences are logged as `[vertex-check]`. `RG_SELFTEST=vertices` and `RG_SELFTEST=triangles` check the same on random draws (`src/native_producer.cpp`) |
| `RG_NATIVE_JOIN_DRAWS=0` | Under the native pipeline: send every mesh draw call apart. By default a call with the same state as the one before (pipeline, uniforms, textures and samplers, scissor, blend constants), its indices right after that one's, is drawn by it: the same triangles in the same order, so the same pixels, in fewer calls. The `[native-pipeline]` line counts the calls and those joined. Off while `DQ8_GFX_GPU_TIMES` labels the calls (`thirdparty/dq8-gfx/src/gfx/native/native_meshes.cpp`) |
| `RG_DEV_TOOLS=1` | The developers' tools left in the game come back (the menu's "Developer tools"; `src/dev_tools.h`) |
| `RG_TEXTURE_PACK=DIR` | Read that one texture pack, a folder or a `.zip`, instead of `textures\hd` and `textures\packs` ([TEXTURE_PACKS.md](TEXTURE_PACKS.md)) |

### Diagnosis

Scripted input, traces, watches, the profiler, and switches that turn one of
the project's fixes off to compare.

| Variable | Effect |
|---|---|
| `RG_UI_SCRIPT=file\|text` | Drive the menu for tests and screenshots: `<guest frame> <command> [args]` entries, `;`-separated (see `thirdparty/dq8-gfx/src/ui/ui_script.cpp`); `notify icon=NAME text` shows a notice with that icon, `icons` every icon at the menu's sizes |
| `RG_MOUSE_TEST=DX,DY,FROM,TO` | With the mouse camera on, DX and DY counts of mouse motion (right and down) at each camera's take while the game's pad reads are from FROM to TO, for a bench run without a mouse (`src/mouse_camera.h`): compare a frame against the same push of the right stick in `RG_INPUT` (68 counts a frame are a full push exploring, at 1.0x) |
| `RG_INPUT="30:CROSS:150,..."` | Scripted pad input: seconds, buttons (`+`-joined; `LUP` etc. for the left stick, `RUP` etc. for the right), milliseconds; with `RG_INPUT_CLOCK=pad` both numbers count the game's pad reads, so a script replays alike at any host speed |
| `RG_SPEED=N[@READ][,N@READ...]` | The game's speed, as the menu's fast-forward (`2` = F4 at its default, `0` unpaced), from the start or from that pad read (the clock `RG_INPUT_CLOCK=pad` counts, not vsyncs); a list changes it again at later reads, by growing reads (`0@8600,1@54000`: unpaced through a long stretch of scenes, normal again for what is measured); for scripted runs, whose hidden window never runs the menu or its `RG_UI_SCRIPT`. A scripted walk keeps its timing only at the speed it was written for, so start it after the input (`native-perf.sh`'s walk ends at pad read 3600: `@3700`). The log's `[speed]` lines, one a step, show what was parsed; a value that does not parse (or is not finite) is ignored there, not run unpaced. A step is taken at the first present after its read, so unpaced it lands a few reads late |
| `RG_MC0_DIR=path` | Memory card folder instead of `disc/mc0` (`mc1` is its sibling). The benchmarks point it at `build/run/mc0-bench`, a copy holding only the save they load, since a second save changes what the scripted load menu picks |
| `RG_FORCE_ENCOUNTER=1` | A battle at the first steps wherever the field has enemies: the encounter countdown is cut before each tick (`src/debug/encounter.cpp`), and each battle's start is logged with its pad read; the battle bench (`walk.sh BATTLE=1`) sets it |
| `RG_FORCE_CHALLENGE=KIND[,MEMBER]` | Every random battle opens with a Challenge of that kind, without the game's roll (`src/debug/challenge.h`): 1 one member alone within a time limit, 2 no abilities or items within one, 3 no damage taken, 4 every enemy within one. MEMBER, for kind 1, is a character id (0 Jaster, 1 Kisala, 2 Simon, 3 Steve, 4 Deego, 5 Jupis, 6 Lilika, 7 Zegram), taken as given, the party's leader when left out. The story's battles and the monster chests keep their own. With `RG_FORCE_ENCOUNTER=1` the first steps bring one. Each battle's line, `[challenge]`, says what it got, kind 1's with the ids of the members fighting. The play records' Challenge counts by member go wrong: a kind 1 the game rolled stays counted as started for its member, and a forced one won counts as cleared for a member it never started for |
| `RG_FORCE_BURNING_STRIKE=LEVEL` | The Burning Strike gauges of the members fighting filled to that level, 1 to 3 (a strike of 5, 7 or 9 presses), at each battle's start and again as soon as a strike ends, to test it without filling a gauge by play (`src/debug/burning_strike.h`). The leader starts it as in play, R1 held and Square, facing an enemy close by and about level with it; the battles that do not allow it still do not, and a member knocked out loses the gauge until the next battle. The gauge's emptying after a strike is not seen. The gauge on screen shows only where the game shows it (story flag 0x3ED set, and someone in the party who has learned the strike's ability); the strike needs neither. The gauges stay as written, also in a save made with it on, in place of what play had earned: test on a copy of the card. Each gauge written is logged as a `[burning]` line. In the battle bench's battle (four Dragonflies, which fly) the game never found one in front: by script, add `RG_FORCE_RETURN='0x232DE0@0x1FC7A0>=0x80'` (the search for the enemy in front, as the leader's control asks it, turned to the battle's first enemy) and press `R1+SQUARE`, while that enemy lives: a strike at a defeated one was not tried |
| `RG_FORCE_RETURN=RULE,...` | Main-ELF functions answer what a test needs, to open a screen no save reaches yet (`src/debug/force_return.h`): `ADDR=V` returns V, `ADDR>=V` at least V, `ADDR<=V` at most V (signed 32-bit), and `ADDR@RA` before the sign keeps the rule to the calls returning to RA (the jal's address + 8), so the rest of the game still gets the true answer. The function still runs; only v0 changes once it has returned, also for a call unwound at a safe point (`src/return_hook.h`). Numbers are hex with `0x`, else decimal; addresses a multiple of 4. At most 16 functions a run. `'0x29AC50=1,0x3CD5B0@0x2B0090>=8'` opens the Frog Log and the Rare Items tab's "Ancient Key Pieces" heading on the bench's early save. Quote it in a shell (`>`, `<`). Logs each rule and its first 4 uses, warns about an RA not right after a call; like `RG_TRACE`, it misses a function reached by a tail `j` |
| `RG_TRACE=0xADDR,...` | Log calls of main-ELF functions with guest thread, sp, ra and a0-a3 (`RG_TRACE_PEEK` words, `RG_TRACE_ARG0` offsets from a0, `RG_TRACE_LIMIT` calls each, default 16), and v0 on return. Like a hook, it sees only the calls that go through the function table: not a function reached by a tail `j` ([HOOKS.md](HOOKS.md)). A return line whose pc is not ra was unwound at a safe point, and its v0 is not the result |
| `RG_DUMP=0xFUNC:file` | Append each call of a `FUNC(dst, src, size)` to file: dst, size and the bytes at src |
| `RG_WATCH=0xADDR,...` | Print guest words, I/O registers included (not the EE timers', which only the EE thread may read), every `RG_WATCH_MS` (default 1000) |
| `RG_HWWATCH=0xADDR` | x86 debug register on a guest word: writes leaving a value in `RG_HWWATCH_RANGE=lo-hi` (default the main stack) print the writer's stack (`RG_HWWATCH_READS=1`, `RG_HWWATCH_READER=0xFUNC`, `RG_HWWATCH_DELAY=s`); at most 64 reports a run. The stack is the host's, as `roguegalaxy.exe+0xOFFSET`: 0x140000000, the executable's image base, plus OFFSET is the address `llvm-symbolizer --obj=build/game/src/roguegalaxy.exe` takes. Windows only |
| `RG_PROFILE=out.txt` | Sample all threads for `RG_PROFILE_SECONDS` (default 20) from `RG_PROFILE_START` seconds in (default 0); report with `tools/profile/report.py` (`RG_PROFILE_STACKS=1` also records the callers of samples inside the executable, which the report skips). It records each thread's cycles and the game's flips too: `report.py PROFILE EXE --cost` gives what each function costs a thread in Mcycles per game frame (the thread's cycles shared out by the samples that found it had run), and `report.py --a EXE PROFILE... --b EXE PROFILE...` compares the game thread in two builds (`PROFILE=1` in walk.sh; sampling slows the threads, so compare only profiles taken alike). Windows only, as are the `RG_PROFILE_*` rows below |
| `RG_PROFILE_THREAD=NAME` | With `RG_PROFILE`: sample only the threads whose name starts with NAME (`VIF1`, `GIF`, `GSWorker`, `GameThread`), for many more samples of one |
| `RG_PROFILE_ON_MARK=1` | With `RG_PROFILE`: a window of `RG_PROFILE_SECONDS` at each F9 instead, into `out-1.txt`, `out-2.txt`, ... (numbered on from the last file already there; an F9 during an open window is folded into it) |
| `RG_PROFILE_BEFORE=S` | With `RG_PROFILE_ON_MARK=1`: sample all the time (every 5 ms; about 9% of the VIF1 thread at the boss gate) and put the S seconds before each F9 into its window too |
| `RG_PROFILE_AUTO_MS=N` | With `RG_PROFILE_BEFORE`: a hitch opens a window by itself (a frame N ms long and three times the usual, or the frame rate halved for a few frames), of the hitch and half a second either side, at most 30 a run |
| `RG_PROFILE_INTERVAL_MS=N` | The pause between two sampling rounds (default 1 for a window, 5 when sampling all the time with `RG_PROFILE_BEFORE`) |
| `RG_STALL_SECONDS=15` | When no frame has been flipped for that long while the game is not paused, the log gets every guest thread's state (what it waits on; the running one's registers and the addresses it passes over the next second) and every host thread's stack (Windows only; `exe!0x...` frames resolve with `llvm-symbolizer --obj=build/game/src/roguegalaxy.exe`, from the toolchain's `bin`), again every minute; the same when the main thread has waited in one place that long, without a flip of its own, while the game flips; `RG_STALL_WATCH=0` turns the watchdog off |
| `RG_POS_TRACE=1` | Log every call that puts a character somewhere it did not walk to (`CharaSetPos`, `CharaSetPosXYZ`, `CharaPlaceAt`: character, id, old and new position, caller), and any character still falling after 90 movement updates, with where it fell from |
| `RG_JUMP_TRACE=1` | Log the party leader's movement updates while off the ground (host time, position, step-scaled velocity, the motion's displacement, the action mode and the gravity flags, one line per `CharaMoveCollideMaybe`; `=2` logs the moves on the ground too, for the speed ramps; `=3` every character's, tagged with address and id, and for enemies every move with what drives it and every move request with its caller; `=4` every character's moves on the ground too, for a party following its leader): compares a jump's arc and timing between the 30 and 60 fps modes |
| `RG_SCENE_TRACE=1` | Prints each change of the game's mode and phase and of the main menu's state (`[scene]` lines; the quick scenes go by the mode and the warp's script) |
| `RG_UPDATE_AS=VERSION` | The check for a newer release (`src/update_check.h`, the menu's "Check for new versions") takes this build for that version, to see the notice; scripted runs (`RG_INPUT`) never check |
| `RG_SELFTEST=gs` | Check the code changed in vendored dependencies, then exit; `texreuse` checks the texture reuse cache (`RG_NATIVE_TEXTURE_REUSE`) against full hashes, `vertices` the mesh draws' vertex copy and `triangles` their triangles (`RG_NATIVE_VERTEX_CHECK`), `vu1simd` the VU1 strips' four-lane decoding (`RG_VU1_SIMD_CHECK`), `registers` the packets that only write registers (`RG_NATIVE_2D_CHECK`), `all` does all six (another value checks nothing) |
| `RG_EE_CVT=round` | Diagnostic: float-to-int conversions round, as the runtime used to, instead of truncating as the EE does |
| `RG_EE_TIME_SLICES=1` | Diagnostic: threads of one priority take turns by time again, as before patch 0053. The EE kernel has no such turns, and with them a load could lose pieces of the map (the loading screen's thread against the main one) |
| `PS2X_EE_ROUNDING=nearest` | Diagnostic: guest float math rounds to nearest, the host default, instead of toward zero as the EE does (patch 0003) |
| `RG_VU0_FLAGS=0` | Keep the generated code for the game's three VU0 macro-mode bounding-box tests (`AabbOverlap`, `AabbContains`, `AabbContainsPoint`) instead of the host versions in `src/vu0_flags.cpp`; the recompiler updates the VU0 status and MAC flags in the functions that read them (`patches/ps2recomp/0017`), so both answer alike. `=check` runs the generated code and counts where it disagrees with the host versions |
| `RG_LIBC_RAND=0` | Leave the game's `rand` (0x133710) to the runtime's libc stub, which returns 15 bits, instead of newlib's generator in `src/libc_rand.cpp`: the game divides every random number by 2^31, so with the stub they all come out 0, and a party member's AI froze the game that way ([STATUS.md](STATUS.md), "The freezes"). For comparing only |
| `RG_MOVIE_AUDIO=game` | The game's own movie PCM callback, which drops packets the runtime's demux delivers too early (noise) |
| `RG_STICK_SQUARE=0` | Hand the game the host's round analog stick range as it is. By default `src/stick_response.cpp` reshapes both sticks onto the DualShock 2's square range (the direction and the pushed distance stay, the distance counts as the longer axis, so a full diagonal reads full on both), which the game's run threshold was tuned for: with a round stick the party only runs within about 20 degrees of each of the four directions and walks in between |
| `RG_ART_FIXES=0` | Leave the game's pictures as the disc has them instead of fixing their slips as they load (`src/art_fixes.h`): the Revelation menu's "Player" and "Party" keep the pink dots at their corners, as on the console, and Typeface letters leaves those two words as the game draws them (its table knows the fixed picture's). For comparing only |
| `RG_TEXTURE_DUMP=DIR` | Write each piece of 2D art drawn (font glyphs, icons, window pieces) once into DIR, named by its content; `debug\RogueGalaxy-collect.bat` sets it to `textures\collected`, for making a pack |
| `RG_TYPEFACE_TRACE=1` | Log the font pages Typeface letters reads, the palettes its glyphs turn up with, each text style's border mode, each glyph, border and shadow it draws, and each piece of the menus' pictures drawn, with the digit, letter or word it is or that the table does not know it; `=palettes` also keeps every palette's regions asked about (slower: for finding a font's palette), and logs the regions of a text's height that are no glyph it knows (with RG_TYPEFACE_SHEET, their texels as DIR/nocell_<palette>_<place>_<size>.png); `=timing` logs only, every two seconds with work, the glyphs drawn (their time queued and drawing), the time from the renderer's first asking to the picture handed over, and the longest queue |
| `RG_TYPEFACE_SHEET=DIR` | As each font page is read, write DIR/typeface_<font>_<scale>x.png: every glyph Typeface letters redraws, the console's enlarged beside the typeface's plain and bold, and the plain over its border and over its shadow (and DIR/typeface_<font>_<scale>x.txt, which glyph each entry is); and each piece of the menus' digits, font and words as it is first redrawn, the console's beside it, as DIR/piece_<set>_<code>_<size>_<scale>x_<key>.png (the character's hex code, or c and the cell for an accent; the key keeps each language's copy apart; piece_word_<word>_<x>-<y>_... for a word, by its place in its picture). Made from the disc's pages: keep it on your machine |
| `RG_TYPEFACE_SHEET_SCALE=N` | The scale of those sheets, 2 to 8 (default 4) |
| `RG_TYPEFACE_DRAWERS=N` | The threads that draw Typeface letters' glyphs, 1 to 16 (default a quarter of the processors, two to four), for comparing with `RG_TYPEFACE_TRACE=timing` |
| `RG_TYPEFACE_AHEAD=0` | Typeface letters draws no glyphs ahead (by default, the first glyph of a font asked in a style queues the font's others in that style, and a scene asking for its name card's file queues the card), for comparing with `RG_TYPEFACE_TRACE=timing` |
| `RG_TYPEFACE_GAP=N` | Typeface letters draws each glyph as wide as the console's ink less N tenths of a console pixel (0 to 40; default 5; the digits of Rogue Letters Digits 1 pixel less, the files' and the Insectron's 1.5), before the font's stroke growth, so the gaps between letters are even, for comparing (the digits of the menus' pictures, the money's and the damage's; not the dialogue's, menus' and names', Rogue Letters, Rogue Letters Menu and Rogue Letters Names, whose glyphs keep their own widths, nor any font's "+", as wide as it is tall on the screen) |
| `RG_TEXTURE_DUMP_WHOLE=DIR` | Write each texture the game builds, whole, as `TEX0HASH-CLUTHASH-BITS.pam` ([TEXTURE_PACKS.md](TEXTURE_PACKS.md)) |
| `PS2X_AUDIO_DUMP=file` | Framework: copy of the audio output, raw 48 kHz s16 stereo |
| `PS2_VU_PROGRAM_PROFILE=DIR` | Framework: records the VU1 programs that run on the interpreter into DIR; the next configure and build compile in what `build/vu1-profile` holds (`debug\RogueGalaxy-profile.bat` sets that folder; VU1 programs in [BUILDING.md](BUILDING.md)) |
| `PS2_VU_AOT_PROFILE=FILE` | Framework: records the VU blocks the interpreter runs; the build compiles every `build/vu-blocks/*.txt` ([BUILDING.md](BUILDING.md)) |
| `PS2_VU_EXECUTION=interpreter` | Framework: every VU program on the interpreter, none compiled; for comparing |
| `PS2X_EE_SAFE_POINT_SLOW=1` | Framework: every guest safe point runs the scheduler's whole checkpoint, as before patch 0051, instead of comparing the EE clock with the next cycle anything can be due at; the same decisions, slower, for comparing |
| `PS2X_TAIL_JUMP_UNWIND=1` | Framework: a jump through a register other than `$ra` goes back to the scheduler, as before patch 0056, which enters its target from there, instead of calling the target's function in place; for comparing |
| `PS2X_EE_HOST_SLEEP=0` | Framework, Windows: the waits for a vblank spin their last millisecond, as before patch 0057, a guest polling on short alarms spins its whole wait, as before 0059, and the GS worker (with "Native renderer" off) spins in its waits for work, as before 0060, instead of sleeping on a high-resolution timer; for comparing |
| `PS2X_EE_HOST_SLEEP_LEAD_US=N` | Framework, Windows: a vblank wait's timer sleep ends N µs before the deadline (default 250) and the wait spins the rest, and a polling guest's sleep ends as long before a vblank; 0 never spins and can wake up to the timer's interval (0.5 ms) late |
| `PS2X_IOP_NATIVE=0` | Framework: the loops a game has done in C++ on the emulated IOP (patch 0058; in Rogue Galaxy, `PCMPLAY.IRX`'s mixing loop, `src/pcm_mixer.cpp`) run on the interpreter, as before; for comparing |
| `PS2X_IOP_NATIVE_CHECK=1` | Framework: each such loop runs both ways, in C++ on a copy of IOP RAM and on the interpreter, whose work the IOP keeps: registers, instruction count and RAM compared at every entry, and from 4,096 random starts when its module loads (`[iop] native check` lines; one that says `differs` is a bug) |
| The framework's other `DQ8_*`, `PS2X_*` and `PS2_VU_*` | Its own diagnosis switches: the code by each `getenv` in `thirdparty/PS2Recomp/ps2xRuntime/src/lib` says what it does |

### Renderer internals

The GS backend, the VIF1 and VU1 threads, and the native VU1 work.

| Variable | Effect |
|---|---|
| `RG_GS=sw` | Software GS rasterizer instead of the SDL3 GPU backend |
| `RG_GS_NO_WINDOW=1` | Present through the runtime's window instead of SDL's |
| `RG_GS_WORKER=0` | Run the GS backend on the game's thread instead of its own worker thread |
| `RG_PRESENT=vblank` | Present at host vblanks instead of on the game's flips |
| `RG_PRESENT_TICK=1` | Shows a flip only at a guest vsync tick, as before: a flip that lands just after the presenter's look at a tick waits for the next one, so at 30 fps frames reach the screen 1 and 3 ticks apart in turn, and at 60 fps the next flip replaces it there, unseen. By default, in the game's own window (not `RG_GS_NO_WINDOW`) and with the GS worker (not `RG_GS_WORKER=0`, which presents at vsyncs, as `RG_PRESENT=vblank` does), a flip is shown at the presenter's first pass after it lands (`src/flip_pacing.h`, `showLateFlip`; the native pipeline's switch is `RG_NATIVE_PRESENT_TICK`) |
| `RG_VIF1_THREAD=0` | Run VIF1 lists (VU1) on the game's thread instead of their own |
| `RG_GIF_THREAD=0` | Run the GS packets of the VIF1 lists on the VIF1 thread instead of a GIF stage of their own |
| `RG_GS_DEPTH_READS=queue` | Serve the game's depth readbacks through the GS worker queue |
| `RG_CROP=N` | GS pixels left off each edge of the picture (default 2: the border the game leaves black or half drawn, which a television's overscan hid; 0 shows the whole frame) |
| `RG_GS_CAPTURE=DIR` | F7 writes the next frame's batches, GS memory and the renderer's target trace (`RG_GS_FRAMELOG`'s files, as `DIR/capture-N.txt`); `debug\RogueGalaxy-capture.bat` sets it to `build\captures`, for a picture that looks wrong |
| `RG_GS_TIMING=1` | Time every GS backend call on both sides of the worker queue, every 2 s |
| `RG_GS_CENSUS=1` | Every 2 s, the draw states the GPU backend only approximates (destination alpha test and the like), and draws whose scissor is wider than their buffer; `RG_GS_SKIP=MASK:VALUE` drops draws by TEST register |
| `RG_GS_FRAMELOG=file@N` | Every batch, transfer and clear of one frame, once the game's pad read count reaches N, with GS memory as `file.vram` (`@N#K` also before batch K); `RG_GS_FRAMESKIP=A-B,...` leaves batches of that frame out (`A-` to the end); `RG_GS_TRACE_BEFORE=M` turns the backend's target trace (`DQ8_GFX_TRACE_TARGETS`, a line per transfer and ownership move) on from M pad reads before that frame to its end; `RG_GS_FRAMELOG_COUNT=K` logs the K-1 frames after it too (120 in all at most), as `file.1.txt`, `file.2.txt`, ... (the path without its extension), each with its `.vram` |
| `RG_VU1_REPLAY=file` | Every VU1 program run in full (code, data memory and registers it starts with, the packets it kicks), for `tools/vu1/oracle`; `RG_VU1_REPLAY_FROM=N` and `RG_VU1_REPLAY_LISTS=M` choose the DMA lists (`src/debug/vu1_replay.h`) |
| `RG_VU1_REPLAY_AFTER=1` | With `RG_VU1_REPLAY`: also the data memory each run ends with, the state a following run reads (`RG_VU1_REPLAY_FROM` is 1 and `RG_VU1_REPLAY_LISTS` 30 unless set) |
| `RG_VU1_HARVEST=DIR` | A few samples of every VU1 program DIR has no file for yet, a file each in `RG_VU1_REPLAY`'s format, to leave on while playing (`tools/vu1/oracle/harvest-play.sh`); `RG_VU1_HARVEST_SAMPLES` (4), `RG_VU1_HARVEST_CHUNKS` (64 MSCNTs a sample), `RG_VU1_HARVEST_SPACING` (300 lists between samples); see [VU1-NATIVE.md](VU1-NATIVE.md) |
| `RG_VU1_NATIVE=MODE` | The VU1 programs done natively (`src/vu1_native.h`): `check` compares them with the VU1 as the game runs, `1` sends their packets in place of the VU1's, `skip` does so without running the VU1, `gpu` sends the chunks as meshes the GPU transforms (`gs_native.vert`); unset, `gpu` with the native renderer and off without it; a `[vu1native]` line every 2 s. `RG_VU1_NATIVE_CHECK_EVERY=N` checks one chunk in N (every check costs the VU1's run, the native build and two decodes on the VIF1 thread; checking all halved a boss fight's frame rate). `DQ8_GFX_NATIVE_CPU=1` expands the meshes on the CPU instead, `DQ8_GFX_NATIVE_CULL_FLIP=1` culls the other face. The chunks slot E clips stay on the VU1; with the native renderer `RG_VU1_CLIP_ON_GPU=1` sends those of the programs with a mesh to the GPU, clipped at E's near and far planes (`gl_ClipDistance`). Under the native pipeline it is on by default (there is no GS to draw the VU1's packets; `=0` keeps them on the VU1) and the producer cuts them as E does; otherwise off until the clipped vertices' depth is right (the October 29 field walk loses a wall's texture and part of a ledge with it on); it halved the VIF1 thread's load in a battle, 45% to 19% of the wall |
| `RG_VU1_SIMD_CHECK=1` | The strips' vertices, bounds and depths, which the VU1 programs done natively decode four lanes at a time (SSE 4.1), are also made by the scalar copies used before and compared bit for bit, every chunk (nothing changes on screen); the `[vu1native]` line's `simd check: N checked, differ M, another NaN K` must keep M at 0, and the first differences are logged. K counts a NaN where the old copy had another NaN: which of two NaNs an operation returns follows the order the compiler gives its operands, in either copy. `RG_SELFTEST=vu1simd` checks the same on random VU memory (`src/vu1_native.cpp`) |
| `RG_VU0_NATIVE=0` | The game's one VU0 micro program (the matrix from scale, rotation and translation behind `MatFromSRTVu0` and `MatRotateVu0`) on the VU0 rather than natively (`src/vu0_native.cpp`; on with the native renderer, `1` on without it). Recognised by the hash of its code at entry 0, else the VU0 runs it. `cmake --build build/game --target rg_vu0_check` then `build/game/src/rg_vu0_check disc/SCUS_974.90` compares it with the VU0 on synthetic inputs, every register bit for bit |
| `DQ8_GFX_NATIVE_NO_CULL=1` | With `RG_VU1_NATIVE=gpu`: draw the meshes wholly off screen too |
| `RG_VU1_CAPTURE=FILE` | The VU1 data memory each program starts with (16 KiB a start), for `tools/vu1/capture_report.py`: `RG_VU1_CAPTURE_MAX` starts (4000), then only the matrices for `RG_VU1_CAPTURE_LISTS` more DMA lists (1500) |
| `PS2X_VU_FMAC_FLAGS=1` | Compiled VU1 programs queue the flags of every FMAC result, not only the ones a flag reader can still see (patch 0006); for comparisons |
| `RG_JITTER=1` | Experimental: the 3D scene's draws move by a Halton(2,3) offset of up to half a host pixel each frame, the first step of a temporal upscaler; `RG_JITTER_SCALE=F` multiplies it (1 unless set; 4 makes it easy to see) |
| `RG_CAMERA_LOG=N` | Every N presents, the cameras the scene's draws ran under since the last line, busiest first, with their projection; needs `RG_JITTER` |
| `DQ8_GFX_PROFILE_CYCLE` | Tags the scene's draws with the VU1 program that made them, as `RG_JITTER` does (`src/vif1_thread.cpp`); the backend's profile cycle it is named for is no longer in the code |
| `RG_TEXTURE_PACK_DECODE=1` | Decode every picture of the texture packs on the CPU, instead of sending the BC1, BC2, BC3 and BC7 ones to the GPU compressed; to compare |
| `DQ8_GFX_STATS_EVERY=N` | A `[gfx]` stats line every N presented frames (off unless set; `Rogue Galaxy.exe`, `rogue-galaxy.sh` and the `debug\` launchers set 60, `debug\RogueGalaxy-hitches.bat` 10) |
| `DQ8_GFX_PRESENT_LOG=FILE` | A CSV line per present to the window, for frame pacing, in milliseconds: when the game flipped the frame and when the presenter took it, its kind (`flip`; `vblank`, shown at a vsync with no flip: loading, movies, and every frame with `RG_PRESENT=vblank` or `RG_GS_WORKER=0`; `refresh`, the last frame again), the waits for the GS worker to reach it (under the native pipeline, for its composing), for its drawing on the GPU (fence; under the native pipeline with two frames in flight, the drawing of the frame before) and for a swapchain image (acquire), and when the present went out (-1 for what did not happen: no flip, or nothing to the window, hidden or minimised). The stats line's "longest frame" is taken earlier, when a frame is prepared. `python tools/bench/present_log.py FILE [FROM TO] [--hz HZ]` sums it up |
| `DQ8_GFX_FRAMES_IN_FLIGHT=1` | Under the native pipeline, the presenting thread waits for the GPU to draw each frame before it shows it and records the next, as before: the GPU idles while a frame is recorded. Unset (2), it waits for the frame before and records the next one while the GPU draws this one: a frame costs the larger of the two times instead of their sum, for up to a frame more between the pad and the screen when the GPU is the limit. The log says `[gfx] native frames in flight: N`. The GS display always waits for its own frame |
| `DQ8_GFX_SHOW_FPS=1` | The backend's frame rate in the window title; `RG_SHOW_FPS=1` sets it with `RG_GS_NO_WINDOW=1` |
| `DQ8_GFX_HIDDEN_WINDOW=1` | The window is never shown or raised, for scripted runs; the GS work is the same, and frames still reach `DQ8_GFX_SCREENSHOT_DIR` (`tools/bench/walk.sh` sets it) |
| `DQ8_GFX_REMOVE_LINE_BLEND` | Set: no PS2 one-line display blend, for runs without the menu (the trace replay). In the game the menu's setting replaces it at start: use `RG_SETTINGS_FILE` with `remove_line_blend = 1` instead |
| `DQ8_GFX_NATIVE_CAPTURE=FILE` | When the file `FILE.trigger` exists, the next presented frame is saved as a BMP at FILE, once; `DQ8_GFX_NATIVE_CAPTURE_SERIES=1` deletes each trigger and numbers the frames `FILE.N.bmp` |
| `DQ8_GFX_EFFECT_SCALE=N` | Scale of the blur buffers (0x2C40 and 0x3800, at most 256 pixels wide; `DQ8_GFX_EFFECT_BASES` for others): 2 unless set, 0 for the scene's scale. At 8x they would be 1536x1536; at 2 the frame differs from the scene's scale by 814 of 229,376 pixels at 3x, none by more than 8 levels |
| `DQ8_GFX_GPU_TIMES=1` | Label the GPU work, the GS path's and the native pipeline's, and print `[gputime]` lines every two seconds (GPU ms and count a second per label, heaviest first); Vulkan only, about a tenth of the frame at 8x |
| `DQ8_GFX_NO_DUAL_SOURCE=1` | No dual-source blending: the source-alpha blends go back to the alpha replay (two passes), for comparing frames or a driver without `dualSrcBlend` |
| `DQ8_GFX_NO_NATIVE_PIPELINE=1` | The GPU counts as one that cannot run the native pipeline, to try the start through the GS emulation that follows |
| `RG_PRESENT_LATEST=1` | Flip pacing holds only the newest flip and the presenter waits for it, as before the newest-finished rule (`src/flip_pacing.cpp`): a worker a frame behind can then hold the display at half rate; `0` or empty leaves the rule on |
| `DQ8_GFX_NO_DESTINATION_COPY=1` | No shader that reads the destination from a snapshot: the draws that need it keep their approximation |
| `DQ8_GFX_NO_TEXTURED_OVERONE=1` | A modulated, textured source-alpha blend whose vertex alpha passes 0x80 keeps the attachment's clamped blend instead of the destination copy (the menus' text reads grey again); `0` or empty leaves it on |
| `DQ8_GFX_SUBMIT_DRAWS=N` | A flush of the queued draws submits them once this many are recorded (96 unless set; 0 submits at every flush) |
| `DQ8_GFX_PRESENT_FROM_MEMORY=1`, `DQ8_GFX_DISABLE_GPU_COMPOSE=1` | Present from GS local memory, as the software backend reads it; compose the display on the CPU. Both tell a wrong picture from a wrong readback |
| `DQ8_GFX_TRACE_BATCHES=1` | A line per draw call: its target, pipeline state and geometry |
| `DQ8_GFX_DUMP_TEXTURES=DIR` | Every texture as expanded, named by identity |
| `DQ8_GFX_CHECK_GPU_TEXTURES=1` | Rebuild each texture taken from a render target the old way, by reading the target back, and report texels that differ; it stalls on every readback, so it is for checking changes |
| `DQ8_GS_UPLOAD_TRACE=N` | Every N uploads to GS memory, how they are fed (the payload a call) |
| `DQ8_GFX_FLUSH_ON_TRANSFER`, `DQ8_GFX_NO_CLAIM`, `DQ8_GFX_NO_PASSIVE_DEPTH`, `DQ8_GFX_PATCH_CT32_ONLY`, `DQ8_GFX_NO_COVERED_RELEASE`, `DQ8_GFX_NO_GPU_PADDING`, `DQ8_GFX_CYCLE_SNAPSHOTS`, `DQ8_GFX_NO_ROUND_TRIP`, `DQ8_GFX_CPU_LOCAL_COPY`, `DQ8_GFX_NO_UNCHANGED_SKIP`, `DQ8_GFX_NO_EMPTY_SPRITES`, `DQ8_GFX_NO_WHOLE_UPLOAD_SKIP`, `DQ8_GFX_NO_BLOCK_READS` | Each, when set, puts one of the backend's optimizations back to its old behaviour, for comparing frames (the comment by each `getenv` in `thirdparty/dq8-gfx/src/gfx/backends/sdlgpu/` and `gs/gs_vram.cpp` says which) |
| `DQ8_GFX_SCREENSHOT_DIR`, `DQ8_GFX_SCREENSHOT_EVERY` | Framework: write every Nth frame as PPM |

### Install scripts

The scripts behind `Install.bat`, `Update.bat`, `Install-European.bat` and
`Install-Undub.bat` (`tools/install/`), and Linux's `install.sh`.

| Variable | Effect |
|---|---|
| `RG_OWN_WINDOW=1` | Never open a window of their own. Started with no input, no output and no arguments, as a launcher's Play starts them, they run their batch file again in a new window and wait for it (`tools/install/launchers.ps1`); a script that runs them so, without `-Yes` or `-Iso`, sets this to keep them in its own output. The new window sets it too |
| `RG_OWN_WINDOW=PID` | Linux's `install.sh`, not for setting by hand: started without a terminal, it sets this for the copy it runs in the terminal window it opens, PID being itself, which waits for that copy. The copy asks its questions in dialogs, keeps an error on screen until Enter, and starts the game itself at the end when PID no longer waits (a terminal that returned at once). Any argument but `--play` keeps `install.sh` in the output it was started with |
| `RG_LD_PRELOAD=LIST` | Linux's `install.sh` and `rogue-galaxy.sh`, not for setting by hand: the `LD_PRELOAD` they were started with (Steam's overlay), set aside at their start so that no program of the build prints an `ERROR: ld.so` line for its 32-bit library; `rogue-galaxy.sh` gives it back to the game without the 32-bit files |
| `SDL_VIDEO_DRIVER=LIST` | SDL's: the window systems it tries, in order. Linux's `rogue-galaxy.sh` sets `x11,wayland` when Steam's overlay is in `LD_PRELOAD` and an X display is there, outside gamescope (game mode), unless this or SDL 2's `SDL_VIDEODRIVER` is set: the overlay opens only over an X11 window. `wayland` keeps the window on Wayland, without the overlay |
| `RG_CLOSE_WITH_GAME=1` | Set by `Install.bat`, `Install-European.bat` and `Install-Undub.bat`, not for setting by hand: when the player starts the game at the end of an install (or of `Install.bat -Updating`, which `Rogue Galaxy.exe` runs after an update), `install.ps1` waits for it and ends with code 10, and the batch file then ends with 0, without its pause, which closes its window (a terminal of one's own, where `Install.bat` was typed, waits for the game too and stays). The game does not inherit it. Without it (`Update.bat`, a script that runs `install.ps1` itself) the game is started and `install.ps1` ends at once, with 0 |
| `RG_INSTALL_THEN=text` | Set by `Install-European.bat` and `Install-Undub.bat` when they install the game first (`tools/install/launchers.ps1`), not for setting by hand: `install.ps1` says the text again when the install is done, as its window may close with the game |
