# Architecture

Emulate is an emulator framework in the spirit of MAME, built on
[eacp](https://github.com/eyalamirmusic/eacp) and
[MakeASound](https://github.com/eyalamirmusic/MakeASound). Arcade hardware
comes first; other system types later reuse the same core. The full plan and
its open questions are in `plan.md`.

## Layout

The tree follows eacp's: `Lib`, `Apps`, `Tests`, `Docs` and `CMake`.

- `Lib/Emulate` (target `Emulate`): the emulation core. Components (CPUs,
  sound chips, video hardware, I/O), a scheduler with time slices, timers and
  interrupt lines, memory maps with read/write handlers and bank switching,
  and later save states through Miro reflection. CPUs live under
  `Lib/Emulate/CPU/<Name>`.
- `Lib/AudioSync` (target `AudioSync`): a lock-free ring buffer of sample
  blocks that reports its fill level, a band-limited resampler whose ratio can
  change while running, a rate controller that keeps the buffer half full,
  and simple filters with DC removal. It depends only on MakeASound's core,
  knows nothing about emulation and follows MakeASound's conventions, so it
  can be offered to MakeASound as a PR once proven.
- `Lib/SettingsStore` (target `SettingsStore`, namespace `eacp::Settings`):
  `Store` keeps one reflected struct (`MIRO_REFLECT`) between runs as a
  JSON file, `{"version": n, "settings": {...}}`, by default in the app's
  per-user folder (`FilePath::appSupportDirectory()`). Loading starts from
  the struct's defaults and takes only the keys the file has with values of
  the right kind (the file is laid over the defaults' own JSON first, and a
  list in it replaces the default list whole, read into fresh elements);
  unknown keys are ignored, and a missing, unreadable or
  wrongly shaped file leaves the defaults and says so (`LoadResult`). A file
  of an older version passes through an `upgrade` hook first. Saving writes
  the whole file atomically (eacp's `writeFileAtomically`). It depends only
  on eacp-core and Miro and knows nothing about emulation, so it can be
  offered to eacp, which has no settings class.
- `Apps/Emulator`: the windowed frontend. An `EmulationThread` runs the
  machine; a `ScreenView` (an eacp `GPUView`) uploads each finished picture
  into a texture at the machine's resolution and draws it fitted to the
  window, turned on the GPU the way `MachineInfo::rotation` says the monitor
  was mounted (the convention of the core's `rotatePicture`, with the window
  sized by `getDisplaySize`); `AudioOutput` plays the machine's sound on
  MakeASound's default output through AudioSync. `Emulator [--machine
  <name>] [--roms <path>] [--rom-file <name>]... [--games <list.json>]
  [--pacing auto|display|audio] [--settings <file>]` picks the driver and
  what paces its frames (see "Pacing" below) (ROMs alone are identified; with
  neither it runs the test pattern). `Controls` maps the keyboard and any
  gamepad (eacp `GameInput`) to the cabinet through a `ControlMap` of
  bindings (a cabinet `Button`, eacp key names, gamepad buttons, a stick
  direction), the same for every driver. The default: coin 5/C/Back, 1P
  start 1/Return/Start, 2P start 2, the joystick (up, down, left, right) on
  the arrows/d-pad/left stick, fire Space/Z/Control/South. Beyond
  those: O opens a ROM set with eacp's file picker (identified, replacing
  the running machine only once it has loaded), F5 saves the driver's state
  file (`<app support>/States/<driver>.state`), F7 loads it, and R or
  Backspace held rewinds. See "Threading" below. F2 (or `--crt
  off|clean|arcade` at start) picks the screen's look: Off is the sharp
  nearest-filtered picture; Clean scanlines and Arcade CRT draw it through
  `CrtShader`, one pass at display resolution written in eacp's shader EDSL
  and precompiled for the platform's backend by
  `eacp_add_precompiled_shaders` (`CrtShaderSet.cpp`). It spreads each source
  row into a Gaussian beam averaged over the display pixel's height (so the
  scanlines hold up at any scale), blends four pixels along the row, adds a
  wide glow, a phosphor mask (aperture grille or slot-style shadow mask),
  barrel curvature and a vignette, all in linear light, and follows the
  monitor's rotation. `EmulatorSettings` (with `Controls`, its own target
  so the tests need no window) is what the app keeps through SettingsStore,
  in `<app support>/Settings.json` or `--settings`'s file: the CRT look, the
  pacing mode, the control map, the window's position (and its size, for the
  machine it was sized for) and the folder the ROM picker last used. In-app
  changes are saved as they happen (F2, opening ROMs) and the window's
  placement as the app closes; `--crt` and `--pacing` override the stored
  values for one run (`applyCommandLine`) and are never saved. A file that
  cannot be read is copied aside to `Settings.json.bad` and the defaults
  used. The pacing and the controls have no screen yet and are edited in the
  file; the app's own keys (O, F2, F5, F7, F12, R) are fixed.
- `Apps/Headless`: runs any driver (`--machine <name>`, `--list`, `--roms
  <path>`, `--rom-file <name>`, `--games <list.json>`) for N frames with no
  window or audio device and prints the FNV-1a hash of each frame's
  `Picture` (unrotated) and `AudioBlock`. `--save-at <frame> --state-file
  <path>` writes a state file (`saveStateFile`) once that many frames have
  run; `--load <path>` starts from one (`loadStateFile`, which refuses
  another driver's), so the frames it prints continue the saving run's.
- `Apps/MachineList` (target `EmulateMachineList`): the apps' one
  `DriverRegistry` (from `Lib/Drivers`): the test-pattern machine registered
  first as a `DriverInfo` with no ROMs, so it stays the default, then every
  built-in registrar (`getBuiltInRegistrars()`), plus any `--games` JSON list
  (`addGameList`: `{"board": "<board>", "games": [...]}`, the board choosing
  the parser among `getBuiltInGameListFormats()`; no board, or a bare array,
  is a Midway 8080 list). The Emulator keeps each `--games` list in its
  settings (`gameLists`) and adds them at every start, so O identifies
  their sets without the option. `resolveDriver` picks the driver (by name; with
  ROMs only, `identifyBest`, else the generic board the files fit) and
  `loadDriver` loads it through `loadMachine(driver, source, layout)` with
  the apps' Midway layout rules: `--rom-file`s name the chips (one 8K image,
  or four 2K chips in socket order H, G, F, E); a single image file is the
  whole 8K; the generic `midway8080bw` board, when its own
  `midway8080bw.bin` is absent, takes `<set>.h` to `<set>.e` after the folder
  or zip's own name; any other driver uses its own layout. Samples come from
  the same source when present.
- `Apps/TestMachine` (target `EmulateTestMachine`): `TestPatternMachine`, a
  whole `Emulate::Machine` with no CPU: colour bars, a scrolling checkerboard
  and a bouncing box drawn from the frame number, and a quiet triangle tone as
  a `SoundDevice`. It is the default machine and the one the smoke tests run.
- `Tests/<Suite>`: one NanoTest executable per library, registered with
  CTest. `Tests/Apps` covers the test machine and the machine list, with the
  test machine's frame hashes pinned, and the Emulator's command line and
  pacing (choice, refresh-rate measurement, audio demand), and its settings
  and controls (kept in a temporary folder, the command line's precedence,
  input fed through eacp's `GameInputQueue`) with no window.
  `Tests/SettingsStore` covers the store on its own. Headless adds CTest cases of its own: a
  smoke run, and a state file that replays the frames the saving run went on
  to produce, each for the test machine and for `midway8080bw` on the drivers
  suite's homebrew board test ROM, plus that ROM identified with no
  `--machine`.

Dependencies come through CPM from GitHub: `CMake/Findeacp.cmake` (eacp's
`develop`), `CMake/FindMakeASound.cmake` (MakeASound's `develop`, its default
branch) and `CMake/FindNanoTest.cmake`. eacp is added first so MakeASound
reuses the same copy. `-DCPM_<Name>_SOURCE=<path>` builds a local checkout
for a one-off; nothing of the kind is committed.

## The core and the frontend

The core runs on the machine's own clock and never sees host time. Each
emulated frame (`Machine::runFrame()`) it hands over a `Frame`: one
`Picture` (RGBA8) and that frame's `AudioBlock` (interleaved 16-bit samples
at the machine's rate). Everything in it is deterministic: the same inputs
give the same pictures and samples on every platform and compiler, which is
what lets the headless runner hash frames and audio for regression tests on
every build machine.

The frontend owns everything that touches the host: pacing, audio sync,
input mapping, settings and the game list.

## Threading

The core itself creates no threads and takes no locks; the frontend decides
where it runs. In `Apps/Emulator` three threads meet:

- **Main (display) thread.** Each display refresh `ScreenView::update` calls
  `onRefresh`, which reads the controls (`GameInput::snapshot()`), hands
  them over (`EmulationThread::setInputs`: one bit per `Button` in an atomic
  word, applied to `Machine::getInputs()` before the next frame) and asks the
  emulation thread for one frame (`EmulationThread::requestFrame`, an eacp
  `TaskSemaphore` signal), then
  `takePicture`, which takes the newest finished picture, if there is one, and
  uploads it. The picture shown is the one finished during the previous
  refresh: one frame of latency, never a wait.
- **Emulation thread** (an eacp `Thread` named "Emulation", owned by
  `EmulationThread`). It waits for a request, runs `Machine::runFrame()`,
  copies the picture into a `TripleBuffer<Picture>` and publishes it, then
  hands the frame's `AudioBlock` to `onAudio`. The semaphore is binary, so
  requests that arrive while a frame runs fold into one: a machine slower
  than the display drops refreshes rather than falling behind. The machine
  is touched only by this thread while it runs: the render side only sets
  atomic flags, and before each frame the thread acts on them. A save or
  load request writes or reads the state file (`saveStateFile` /
  `loadStateFile`; a load clears the rewind ring, whose timeline it
  replaces). Each normal frame is followed by `Rewind::afterFrame()` (a
  compressed snapshot every 6 frames, 16 MB at most). While rewinding is
  held, each request calls `Rewind::stepBack()` instead (twice after the
  first, since running the shown frame left the machine one frame past its
  snapshot) and runs one frame from there to show, silently and without
  taking a snapshot, so rewinding moves back a snapshot per refresh and
  play resumes from the frame on screen.
- **Audio thread** (MakeASound's device callback). `AudioOutput` converts each
  `AudioBlock` to a planar float `MakeASound::Buffer` on the emulation thread
  and pushes it into AudioSync's `SyncedStream`; the callback pulls exactly
  what the device asks for. The stream's FIFO is lock-free, and its rate
  controller nudges the resampler (machine rate to device rate) by up to ±1%
  to hold the FIFO half full, which absorbs the display clock against the
  audio clock. Priming, underruns and dropped pushes are handled inside it.

The picture handoff (`TripleBuffer`) is wait-free both ways: three slots, one
being written, one being read, one in the middle holding the newest; a slow
reader skips pictures, a fast one sees each once, and slots are reused, so
nothing allocates after start-up.

Known limits: if the device changes its sample rate or channel count while
running, `AudioOutput` goes silent rather than re-preparing the stream (that
needs the emulation thread paused, as replacing the machine does: the app
destroys the whole `Session` of machine, emulation thread and audio output and
makes a new one).

## Pacing

Frames are paced one of two ways (`Apps/Emulator/Pacing.h`):

- **By the display** (the default): one emulated frame per refresh, as above,
  or one every 2 to 4 refreshes on a display at that multiple of the
  machine's rate (a 60 Hz machine on a 120 Hz display). The audio's rate
  controller absorbs the small difference between the two rates.
- **By audio**: when the machine's rate is too far from the display's for
  that (a 60.6 Hz Namco board or a 57 Hz game on a 60 Hz display, a 50 Hz
  game, a 144 Hz display). The emulation thread runs frames itself whenever
  the stream is short of its target fill (`AudioOutput::getFramesWanted`,
  which is `getTargetFrames() - getNumReady()`): as many as cover the
  shortfall (`getFramesToRun`, at most 4 per wake-up), then it sleeps about
  as long as the surplus takes to play (`getAudioWait`, 1 to 20 ms) or until
  a refresh's request. The machine thus runs at its own rate on the audio
  clock, and each refresh shows the newest finished picture, repeating or
  skipping one now and then. The stream's rate control is turned off
  (`SyncedStream::setRateControlEnabled(false)`), since the producer already
  holds the fill, so the ratio stays at exactly the nominal one. Refresh
  requests still come every refresh and drive what follows the display:
  rewinding (a snapshot per refresh) and a debugger pause or step.

The choice (`choosePacing`) is automatic unless `--pacing display|audio`
forces it. Display pacing is kept when the machine's rate is within 0.5% of
the display's divided by 1 to 4, half the ±1% the rate controller may
apply, which leaves the other half for clock drift and measurement error.
eacp does not report the display's refresh rate, so the app measures it
(`RefreshRateMeter`): the refresh times are taken when the main thread gets
to them and jitter, so it counts whole refresh periods (the intervals'
median, so a missed refresh counts as two and a stall is left out) over the
time they took, across the last 360 refreshes. Until 60 have been seen the
display paces; after that the choice is made again once a second, and
whenever it changes the app prints a `pacing:` line to stderr. Audio pacing
needs a playing audio device; without one the display paces. Forced display
pacing uses the nearest whole number of refreshes per frame.

Once a second the app also prints a status line to stderr when AudioSync's
signals change: underruns, dropped frames, the fill level and the ratio
adjustment, flagged when it sits at its ±1% limit (which, paced by the
display, means the rates are too far apart). Variable-refresh displays could
later show frames at the machine's exact rate with audio pacing as it is.

## The web

There is no web build yet. Because the core is thread-free, a later web
frontend (eacp's single-threaded Emscripten target by default) can step it
from the browser's frame callback with audio-driven pacing, without changing
the core.
