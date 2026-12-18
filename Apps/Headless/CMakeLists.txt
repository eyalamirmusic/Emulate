add_executable(Headless Main.cpp)

target_link_libraries(Headless PRIVATE EmulateMachineList)
set_default_target_setting(Headless)

# The smoke test: the runner steps a few frames and exits cleanly. The hashes
# it prints are compared across build machines by hand for now.
add_test(NAME Headless/runsFrames COMMAND Headless --frames 3)

# A state saved mid-run and loaded by a second run prints the same frames the
# first run went on to print. MACHINE_ARGS picks the machine.
function(emulate_add_replay_test name)
    add_test(NAME Headless/${name}
            COMMAND ${CMAKE_COMMAND}
            -DHEADLESS=$<TARGET_FILE:Headless>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/${name}
            "-DMACHINE_ARGS=${ARGN}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/SaveStateReplays.cmake)
endfunction()

emulate_add_replay_test(saveStateReplays)

# The boards on the drivers suite's homebrew test programs, assembled by
# Tests/Drivers (built with DriversTests, so only when the tests are).
if (TARGET EmulateDrivers AND EMULATE_BUILD_TESTS)
    set(boardTestRom "${CMAKE_BINARY_DIR}/Tests/Drivers/TestRoms/BoardTest.bin")

    add_test(NAME Headless/runsMidway8080BW
            COMMAND Headless --machine midway8080bw --roms ${boardTestRom}
            --frames 3)

    emulate_add_replay_test(midway8080bwStateReplays
            --machine midway8080bw --roms ${boardTestRom})

    # No --machine: the ROMs match no game, so the generic board takes them.
    add_test(NAME Headless/identifiesBoard
            COMMAND Headless --roms ${boardTestRom} --frames 1)

    # The Namco Z80 maze board on its homebrew program and the synthetic
    # graphics and PROMs, written as a ROM set folder by Tests/Drivers.
    set(mazeRomSet "${CMAKE_BINARY_DIR}/Tests/Drivers/TestRoms/MazeRomSet")

    add_test(NAME Headless/runsNamcoZ80Maze
            COMMAND ${CMAKE_COMMAND}
            -DHEADLESS=$<TARGET_FILE:Headless>
            "-DMACHINE_ARGS=--machine;namcoz80maze;--roms;${mazeRomSet}"
            -DFRAMES=240
            -DEXPECTED=e0b402c558c1a16d60fd14a401231ed38e1669c9
            -P ${CMAKE_CURRENT_SOURCE_DIR}/FrameHashes.cmake)

    emulate_add_replay_test(namcoz80mazeStateReplays
            --machine namcoz80maze --roms ${mazeRomSet})
endif ()
