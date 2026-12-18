# SoundTests: the sound chips on the core alone, each rendered straight from a
# scheduler with no processors, plus a machine that mixes all three.
nano_add_executable(SoundTests
        SOURCES AY8910Tests.cpp MSM6295Tests.cpp SN76489Tests.cpp WavetableTests.cpp
        SoundMachineTests.cpp YM2151Tests.cpp
        TARGETS Emulate)
