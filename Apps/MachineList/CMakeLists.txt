# The apps' driver registry: the test-pattern machine, then every built-in
# board's drivers, with the apps' ROM layout rules for loading them. The
# headless runner's --machine and the Emulator's choice both come from here.
add_library(EmulateMachineList STATIC
        MachineList.cpp
        MachineList.h)

target_include_directories(EmulateMachineList PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(EmulateMachineList
        PUBLIC Emulate EmulateDrivers
        PRIVATE EmulateTestMachine)
set_default_target_setting(EmulateMachineList)
