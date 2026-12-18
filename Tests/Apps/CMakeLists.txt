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

# Its debugger's snapshots and addresses, on an 8080 and a 68000, without the
# debugger's windows.
if (TARGET EmulatorDebugBridge AND TARGET emulate-i8080 AND TARGET emulate-m68000)
    nano_add_executable(EmulatorDebuggerTests
            SOURCES EmulatorDebuggerTests.cpp
            TARGETS EmulatorDebugBridge)
endif ()

# Its settings and controls: kept in a temporary folder, read from fed input.
if (TARGET EmulatorSettings)
    nano_add_executable(EmulatorSettingsTests
            SOURCES EmulatorSettingsTests.cpp
            TARGETS EmulatorSettings)
endif ()
