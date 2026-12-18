# Emulate: plan and decisions so far

## Goal
- A cross-platform emulator framework, similar in spirit to MAME, built on EACP and MakeASound.
- The first target is arcade hardware. Other system types can come later on the same core.

## Ground rules
- No MAME code: MAME may be read for inspiration and hardware understanding only. Never copy it, port it line by line, or closely paraphrase it.
- Follow EACP's and MakeASound's code style and conventions. Use their utility functions and types wherever they fit, instead of writing our own.
- Match EACP's folder layout and package management as closely as possible:
  - the same top-level structure (Lib, Apps, Docs, CMake)
  - CMake with CPM, and its formatting config
- Dependencies come through CPM, the way MakeASound fetches EACP (Find modules under CMake/ that pull from GitHub). No local-checkout wiring or workspace.
- Hardware facts (memory maps, chip behaviour, timings) come from datasheets, documentation and reading, and are implemented independently.
- No ROMs ship with the project. Testing uses homebrew, CPU test ROMs, and ROM sets whose owners allow distribution.
  - CPU test programs are downloaded at configure/test time with pinned SHA256 and skipped if missing; never committed.
  - Board tests use our own homebrew programs (small Python assemblers in Tests/Drivers) and our own synthetic graphics/PROM data.
  - Drivers are named after boards, not games. Game ROM lists live in user-supplied JSON, outside the repo.

## What we reuse
- EACP: windows, frame pacing, GPU texture upload, shaders (CRT effects), game input, zip reading, file picking, threads, UI widgets, imgui-eacp for the debugger.
- MakeASound: output devices, its output engine, audio buffers, realtime helpers.
- Mario-EACP is the reference for wiring a framebuffer and audio through both libraries.

## Audio sync (built here, offered to MakeASound later)
- MakeASound is not changed for now. The missing pieces live in Emulate as their own library (Lib/AudioSync, namespace MakeASound::AudioSync).
- The pieces (all built and tested):
  - a lock-free ring buffer for blocks of samples that reports how full it is (SampleFifo)
  - a band-limited resampler whose ratio can change while running (polyphase Kaiser windowed-sinc)
  - a rate controller that keeps the buffer half full (PI, gains derived from buffer size and rate)
  - simple filters and DC removal
  - SyncedStream: producer at one rate → device at another, with priming, underrun recovery and push-jitter correction
- That library depends only on MakeASound's core, knows nothing about emulation, follows MakeASound's conventions, and has its own tests, so it can become a PR once it's proven.
- Before upstreaming: move to Lib/MakeASound/AudioSync, add allocation tests in MakeASound's suites, and decide whether it should share a ring buffer with eacp's AudioRing.
- Default pacing: one emulated frame per display refresh, with audio resampled by up to about ±1%. Fall back to pacing by audio when the game's refresh rate is too far from the display's (not built yet; the hook point is documented in Docs/Architecture.md). Variable-refresh displays can show frames at the game's exact rate.

## Architecture
- The emulation core runs on the machine's own clock and never knows about host timing. Each frame it hands over a picture and its audio samples.
- The core consists of:
  - components: CPUs, sound chips, video hardware, I/O
  - a scheduler with time slices, timers and interrupt lines (time base: int64 picoseconds, rational clocks, no drift)
  - memory maps with read/write handlers, mirroring and bank switching (8-bit data bus for now)
  - save states through Miro reflection (zlib-compressed state files with a header; rewind ring)
- The frontend owns pacing, audio sync, input mapping, settings and the game list.
- The core must be deterministic, so a headless runner can hash frames and audio for regression tests on all build machines. Verified: Headless output and state files are byte-identical across gcc, clang, AppleClang and MSVC.
- See Docs/Architecture.md for the details.

## Decisions taken (were open)
- Threading: the emulation has its own thread. The render side asks for one frame per refresh and takes the newest picture from a triple buffer; audio goes through SyncedStream. The core itself has no threads.
- Web build: not supported yet. The core stays thread-free so it can be added later.
- Branches: EACP and MakeASound are both tracked on `develop` through CPM.

## Roadmap
1. Skeleton — **done**. Repo in EACP's layout, EACP and MakeASound through CPM, scheduler and memory maps, Headless runner, Emulator window.
2. First board — **done**. Midway 8080 black-and-white board (`midway8080bw`): 1-bit framebuffer, shift register, two interrupts per frame, watchdog, sample-based sound from user-supplied WAVs.
3. Audio sync library — **done**, with tests, wired into the Emulator.
4. Z80 boards — **done** for the first one:
   - Z80 core (passes ZEXDOC, ZEXALL, z80test)
   - sound chips: AY-3-8910 (and 8912/8913/YM2149), SN76489 (TI and Sega), 3-voice wavetable
   - video blocks: GfxLayout decoding, PROM palettes with resistor DACs, colour lookup, tilemaps, sprites, rotation
   - Namco Z80 maze board (`namcoz80maze`): tiles, 8 sprites, PROM palette, wavetable sound, IM 2 vblank
5. **Done**:
   - 6502 core (Dormann tests, all SingleStepTests with per-cycle bus activity) — done
   - 6809 core (functional, interrupt and cycle tests, ~309k single-step vectors) — done
   - save states, state files and rewind (F5/F7 save/load, hold R to rewind) — done
   - driver registry with ROM identification by name, size, CRC32 and SHA-256 — done
   - CRT shaders (F2: off, clean scanlines, arcade CRT; Metal, D3D12, Vulkan) — done
   - debugger: disassemblers for all four CPUs, side-effect-free peek, breakpoints and stepping, imgui-eacp views (F12: CPU, memory, graphics, audio sync) — done

## Status at the stopping point (2026-12-17, second pass)
- All 73 test suites pass on studio (AppleClang), linux (gcc, clang Debug) and win (MSVC), slow suites included, in both Debug and Release. No assertion fires in Debug.
- Warnings are on for all our own targets, using eacp's helper (`/W4`; `-Wall -Wextra -Wpedantic`, plus `-Wshorten-64-to-32` on clang), and our code builds with zero warnings on all four compilers. `-Wshadow` and `-Wconversion` were measured and left off: they mostly flag eacp's own constructor-parameter naming and sign conversions.
- The Emulator rejects unknown options and bad values: it prints an error plus help and exits with code 2, or 1 if ROMs fail to load. It no longer falls back to the test pattern when a requested machine or ROM set fails.
- Headless runs namcoz80maze on its homebrew program. The build writes the synthetic ROM set to files, and a fixed 240-frame hash matches on all compilers.
- Debugger: a step from a halted CPU stops at the wake-up, or after a limit (default one frame), on all four CPUs. A breakpoint pauses the scheduler's time slice instead of cutting it short, so runs with breaks are identical to runs without them (tested on a two-CPU machine).
- The Emulator has been checked on screen on Windows only (test pattern, the 8080 board rotated portrait, all three CRT presets). Metal and Vulkan have only been built.
- The debugger overlay was seen working on Windows. Breakpoints, stepping and register edits are covered by unit tests but were not clicked through in the app.

## Next steps
- Debugger polish: click through breakpoints and stepping in the app (including the new halted-step behaviour), see it on macOS and Linux, and check NamcoZ80Maze's views.
- On Windows the Emulator is a GUI app, so its error messages don't show in a plain console. Fixing that needs EACP to attach to the parent console.
- Audio pacing fallback for games whose refresh rate is far from the display's.
- Raster effects in the boards (they draw at frame end), more Z80 boards using the AY/SN chips, a 6502 and a 6809 board.
- A settings store (EACP has none), so the CRT preset and controls persist.
- Linux clang Release needs `llvm-ar` on the linux box (`sudo dnf install llvm`).

## Known gaps in EACP (noted, not being fixed yet)
- Windows reads gamepads only through XInput, Linux misses some arcade encoders, and Android has no gamepad support.
- There is no settings class and no control-remapping screen.
- No CRC32 in eacp-core (Emulate has its own small one in Lib/Drivers/Common).
