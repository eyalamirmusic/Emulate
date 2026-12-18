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

    # Its pacing: choosing it, measuring the display, audio demand.
    nano_add_executable(EmulatorPacingTests
            SOURCES EmulatorPacingTests.cpp
            TARGETS EmulatorCommandLine)
endif ()

# Its settings and controls: kept in a temporary folder, read from fed input.
if (TARGET EmulatorSettings)
    nano_add_executable(EmulatorSettingsTests
            SOURCES EmulatorSettingsTests.cpp
            TARGETS EmulatorSettings)
endif ()
