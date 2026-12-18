# Emulate: the emulation core. Machine time, the scheduler, processors, memory
# maps, sound and video output types and the machine base class. It links only
# eacp-core (containers, base64, hashing) and Miro (save states): no windowing,
# no audio devices, no host timing.
add_library(Emulate STATIC
        Core/Device.cpp
        Core/Scheduler.cpp
        Core/Time.cpp
        CPU/InterruptLine.cpp
        CPU/Processor.cpp
        Input/Inputs.cpp
        Machine/Machine.cpp
        Machine/Rewind.cpp
        Machine/StateFile.cpp
        Memory/AddressSpace.cpp
        Memory/Bank.cpp
        Memory/Ram.cpp
        Sound/AudioBlock.cpp
        Sound/AY8910.cpp
        Sound/MSM6295.cpp
        Sound/SN76489.cpp
        Sound/SoundDevice.cpp
        Sound/StepAverager.cpp
        Sound/Wavetable.cpp
        Sound/YM2151.cpp
        Video/GfxDecoder.cpp
        Video/Palette.cpp
        Video/Picture.cpp
        Video/Rotation.cpp
        Video/ScreenTiming.cpp
        Video/Sprites.cpp
        Video/Tilemap.cpp)

add_library(Emulate::Emulate ALIAS Emulate)

target_include_directories(Emulate PUBLIC ${CMAKE_CURRENT_LIST_DIR}/..)
target_link_libraries(Emulate PUBLIC eacp-core Miro)
target_compile_features(Emulate PUBLIC cxx_std_20)

# The debugger's side: disassemblers, breakpoints and stepping.
if (EXISTS ${CMAKE_CURRENT_LIST_DIR}/Debug/CMakeLists.txt)
    add_subdirectory(Debug)
endif ()

# CPU cores live in CPU/<Name>, each with its own CMakeLists.txt defining an
# emulate-<name> target. The core links each one present, and builds its
# Processor adapter beside it.
if (EXISTS ${CMAKE_CURRENT_LIST_DIR}/CPU/I8080/CMakeLists.txt)
    add_subdirectory(CPU/I8080)
endif ()

if (TARGET emulate-i8080)
    target_sources(Emulate PRIVATE CPU/I8080Processor.cpp)
    target_link_libraries(Emulate PUBLIC emulate-i8080)
endif ()

if (EXISTS ${CMAKE_CURRENT_LIST_DIR}/CPU/Z80/CMakeLists.txt)
    add_subdirectory(CPU/Z80)
endif ()

if (TARGET emulate-z80)
    target_sources(Emulate PRIVATE CPU/Z80Processor.cpp)
    target_link_libraries(Emulate PUBLIC emulate-z80)
endif ()

if (EXISTS ${CMAKE_CURRENT_LIST_DIR}/CPU/M6502/CMakeLists.txt)
    add_subdirectory(CPU/M6502)
endif ()

if (TARGET emulate-m6502)
    target_sources(Emulate PRIVATE CPU/M6502Processor.cpp)
    target_link_libraries(Emulate PUBLIC emulate-m6502)
endif ()

if (EXISTS ${CMAKE_CURRENT_LIST_DIR}/CPU/M6809/CMakeLists.txt)
    add_subdirectory(CPU/M6809)
endif ()

if (TARGET emulate-m6809)
    target_sources(Emulate PRIVATE CPU/M6809Processor.cpp)
    target_link_libraries(Emulate PUBLIC emulate-m6809)
endif ()

if (EXISTS ${CMAKE_CURRENT_LIST_DIR}/CPU/M68000/CMakeLists.txt)
    add_subdirectory(CPU/M68000)
endif ()

if (TARGET emulate-m68000)
    target_sources(Emulate PRIVATE CPU/M68000Processor.cpp)
    target_link_libraries(Emulate PUBLIC emulate-m68000)
endif ()
