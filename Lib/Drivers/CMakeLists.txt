set(CMAKE_FOLDER Lib/Drivers)

# EmulateDrivers: the boards, each a Machine in its own folder, plus what they
# share (ROM loading from a folder or zip, sample playback). Included as
# <Drivers/...>. WAV decoding comes from MakeASound's file library.
if (NOT TARGET emulate-i8080)
    message(STATUS "EmulateDrivers skipped (needs the 8080 core)")
    return()
endif ()

add_library(EmulateDrivers STATIC
        Common/Crc32.cpp
        Common/RomLoader.cpp
        Common/RomSource.cpp
        Common/SamplePlayer.cpp
        Common/Samples.cpp
        Midway8080BW/Midway8080BW.cpp
        Midway8080BW/Midway8080BWDrivers.cpp
        NamcoZ80Maze/NamcoZ80Maze.cpp
        NamcoZ80Maze/NamcoZ80MazeDrivers.cpp
        Registry/BuiltInDrivers.cpp
        Registry/DriverRegistry.cpp
        Registry/GameLists.cpp
        Technos68k/Technos68k.cpp
        Technos68k/Technos68kDrivers.cpp)

add_library(Emulate::Drivers ALIAS EmulateDrivers)

target_include_directories(EmulateDrivers PUBLIC ${CMAKE_CURRENT_LIST_DIR}/..)
target_link_libraries(EmulateDrivers PUBLIC Emulate PRIVATE MakeASoundFiles)
target_compile_features(EmulateDrivers PUBLIC cxx_std_20)
