# AppsTests: the apps' shared targets, without a window or an audio device: the
# test-pattern machine and the machine list.
if (TARGET EmulateMachineList AND TARGET EmulateDrivers)
    nano_add_executable(AppsTests
            SOURCES TestMachineTests.cpp
            TARGETS EmulateMachineList EmulateTestMachine)
endif ()

# The Emulator's command line, read without opening its window.
if (TARGET EmulatorCommandLine)
    nano_add_executable(EmulatorCommandLineTests
            SOURCES EmulatorCommandLineTests.cpp
            TARGETS EmulatorCommandLine)
endif ()
