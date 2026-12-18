set(CMAKE_FOLDER Tests)

find_package(NanoTest REQUIRED)

set(NANO_TEST_GROUP_BY PREFIX)

# One suite per folder, each a nano_add_executable over the library it tests,
# which registers every case with CTest: `ctest --test-dir build` runs them all.
foreach (suite Emulate AudioSync SettingsStore I8080 Z80 M6502 M6809 M68000 Sound Video Apps Drivers Debug)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${suite}/CMakeLists.txt")
        add_subdirectory(${suite})
    endif ()
endforeach ()
