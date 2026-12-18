# DriversTests: the boards, run on homebrew programs assembled at build time
# (Midway8080BW/TestRom and NamcoZ80Maze/TestRom, by small Python
# assemblers), so no commercial ROM is needed. The maze board's is also
# written out with its synthetic graphics as a ROM set folder for Headless.
if (NOT TARGET EmulateDrivers)
    return()
endif ()

find_package(Python3 COMPONENTS Interpreter)

if (NOT Python3_Interpreter_FOUND)
    message(STATUS "DriversTests skipped (needs Python 3 to assemble its test ROM)")
    return()
endif ()

set(testRomDirectory "${CMAKE_CURRENT_LIST_DIR}/Midway8080BW/TestRom")
set(testRom "${CMAKE_CURRENT_BINARY_DIR}/TestRoms/BoardTest.bin")

add_custom_command(
        OUTPUT "${testRom}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/TestRoms"
        COMMAND Python3::Interpreter "${testRomDirectory}/Asm8080.py"
            "${testRomDirectory}/BoardTest.asm" "${testRom}" --size 0x2000
        DEPENDS "${testRomDirectory}/Asm8080.py" "${testRomDirectory}/BoardTest.asm"
        COMMENT "Assembling the Midway 8080 board test ROM"
        VERBATIM)

set(mazeRomDirectory "${CMAKE_CURRENT_LIST_DIR}/NamcoZ80Maze/TestRom")
set(mazeTestRom "${CMAKE_CURRENT_BINARY_DIR}/TestRoms/MazeBoardTest.bin")

add_custom_command(
        OUTPUT "${mazeTestRom}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/TestRoms"
        COMMAND Python3::Interpreter "${mazeRomDirectory}/AsmZ80.py"
            "${mazeRomDirectory}/MazeBoardTest.asm" "${mazeTestRom}" --size 0x4000
        DEPENDS "${mazeRomDirectory}/AsmZ80.py" "${mazeRomDirectory}/MazeBoardTest.asm"
        COMMENT "Assembling the Namco Z80 maze board test program"
        VERBATIM)

# The maze program with the synthetic graphics and PROMs of
# MazeTestSupport.h, written as the namcoz80maze driver's ROM set for
# Headless (see Apps/Headless).
add_executable(WriteMazeRomSet NamcoZ80Maze/WriteMazeRomSet.cpp)
target_link_libraries(WriteMazeRomSet PRIVATE EmulateDrivers)
target_include_directories(WriteMazeRomSet PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(WriteMazeRomSet PRIVATE
        EMULATE_BOARD_TEST_ROM="${testRom}"
        EMULATE_MAZE_TEST_ROM="${mazeTestRom}")
set_default_target_setting(WriteMazeRomSet)

set(mazeRomSet "${CMAKE_CURRENT_BINARY_DIR}/TestRoms/MazeRomSet")
set(mazeRomSetFiles)

foreach (file program0.bin program1.bin program2.bin program3.bin tiles.bin
        sprites.bin colour.prom lookup.prom sound.prom)
    list(APPEND mazeRomSetFiles "${mazeRomSet}/${file}")
endforeach ()

add_custom_command(
        OUTPUT ${mazeRomSetFiles}
        COMMAND WriteMazeRomSet "${mazeRomSet}"
        DEPENDS WriteMazeRomSet "${mazeTestRom}"
        COMMENT "Writing the Namco Z80 maze board test ROM set"
        VERBATIM)

add_custom_target(DriversTestRoms
        DEPENDS "${testRom}" "${mazeTestRom}" ${mazeRomSetFiles})

nano_add_executable(DriversTests
        SOURCES
            Midway8080BW/Midway8080BWTests.cpp
            Midway8080BW/RunTests.cpp
            Midway8080BW/SaveStateTests.cpp
            NamcoZ80Maze/NamcoZ80MazeRunTests.cpp
            NamcoZ80Maze/NamcoZ80MazeTests.cpp
            RegistryTests.cpp
            RomLoaderTests.cpp
            SamplePlayerTests.cpp
            Technos68k/Technos68kTests.cpp
        TARGETS EmulateDrivers)

add_dependencies(DriversTests DriversTestRoms)
target_include_directories(DriversTests PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(DriversTests PRIVATE
        EMULATE_BOARD_TEST_ROM="${testRom}"
        EMULATE_MAZE_TEST_ROM="${mazeTestRom}")
