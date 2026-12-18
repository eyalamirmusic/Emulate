set(CMAKE_FOLDER Apps)

# The test-pattern machine, and the apps' driver registry over it and the
# board drivers.
add_subdirectory(TestMachine)

if (NOT TARGET EmulateDrivers)
    message(STATUS "Emulate apps skipped (they need the drivers library)")
    return()
endif ()

add_subdirectory(MachineList)
add_subdirectory(Headless)

# A window and a GPU texture to show the picture in, and an emulation thread.
if (EACP_HAS_GPU AND EACP_HAS_THREADS)
    add_subdirectory(Emulator)
endif ()
