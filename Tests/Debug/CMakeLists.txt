# DebugTests: the debugger's side of the core. The disassemblers and peek need
# nothing but the core; breakpoints and stepping run on the 8080 adapter, and
# the processor debug interface, halted steps and break determinism need all
# four CPU cores.
nano_add_executable(DebugTests
        SOURCES DisassemblerTests.cpp PeekTests.cpp
        TARGETS Emulate)

target_include_directories(DebugTests PRIVATE ${CMAKE_CURRENT_LIST_DIR})

if (TARGET emulate-i8080)
    target_sources(DebugTests PRIVATE DebuggerTests.cpp)
endif ()

if (TARGET emulate-i8080 AND TARGET emulate-z80 AND TARGET emulate-m6502
        AND TARGET emulate-m6809)
    target_sources(DebugTests PRIVATE ProcessorDebugTests.cpp HaltedStepTests.cpp
            BreakDeterminismTests.cpp)
endif ()
