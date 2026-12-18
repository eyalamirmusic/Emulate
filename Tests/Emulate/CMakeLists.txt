# EmulateTests: the core on its own, no window and no audio device. The 8080
# adapter's suite joins it when the 8080 core is part of the build.
nano_add_executable(EmulateTests
        SOURCES AddressSpaceTests.cpp MachineTests.cpp RewindTests.cpp
        SchedulerTests.cpp TimeTests.cpp
        TARGETS Emulate)

if (TARGET emulate-i8080)
    target_sources(EmulateTests PRIVATE I8080ProcessorTests.cpp)
endif ()

if (TARGET emulate-z80)
    target_sources(EmulateTests PRIVATE Z80ProcessorTests.cpp)
endif ()

if (TARGET emulate-m6809)
    target_sources(EmulateTests PRIVATE M6809ProcessorTests.cpp)
endif ()

if (TARGET emulate-m6502)
    target_sources(EmulateTests PRIVATE M6502ProcessorTests.cpp)
endif ()

if (TARGET emulate-m68000)
    target_sources(EmulateTests PRIVATE M68000ProcessorTests.cpp)
endif ()
