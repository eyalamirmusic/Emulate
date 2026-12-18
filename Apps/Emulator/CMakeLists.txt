# The command line and the CRT presets and pacing it names, apart from the app
# so the tests can read command lines and pick pacing without a window.
add_library(EmulatorCommandLine STATIC
        CommandLine.cpp
        CommandLine.h
        CrtPresets.cpp
        CrtPresets.h
        Pacing.cpp
        Pacing.h)

target_include_directories(EmulatorCommandLine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(EmulatorCommandLine PUBLIC EmulateMachineList eacp-core)
target_link_libraries(EmulatorCommandLine PRIVATE AudioSync)
set_default_target_setting(EmulatorCommandLine)

# What the Emulator keeps between runs (through SettingsStore) and the control
# mapping that is part of it, apart from the app so the tests can load, save
# and read them without a window.
add_library(EmulatorSettings STATIC
        Controls.cpp
        Controls.h
        EmulatorSettings.cpp
        EmulatorSettings.h)

target_include_directories(EmulatorSettings PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(EmulatorSettings PUBLIC
        EmulatorCommandLine SettingsStore eacp-graphics)
set_default_target_setting(EmulatorSettings)

# The debugger's emulation side and its address handling, apart from the app so
# the tests can take snapshots and read listings without a window.
add_library(EmulatorDebugBridge STATIC
        Debugger/DebugAddresses.cpp
        Debugger/DebugAddresses.h
        Debugger/DebugBridge.cpp
        Debugger/DebugBridge.h
        Debugger/DebugSnapshot.h
        TripleBuffer.h)

target_include_directories(EmulatorDebugBridge PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(EmulatorDebugBridge PUBLIC Emulate eacp-core)
set_default_target_setting(EmulatorDebugBridge)

eacp_add_app(Emulator
        Main.cpp
        AudioOutput.cpp
        AudioOutput.h
        CrtShader.cpp
        CrtShader.h
        EmulationThread.cpp
        EmulationThread.h
        ScreenView.cpp
        ScreenView.h
        TripleBuffer.h
        BUNDLE_ID com.eyalamirmusic.emulate
        DISPLAY_NAME "Emulate"
        DESCRIPTION "A machine's picture in a window and its sound on the default output.")

target_link_libraries(Emulator PRIVATE
        EmulatorSettings EmulatorDebugBridge AudioSync eacp-sprites MakeASound)
set_target_properties(Emulator PROPERTIES MACOSX_BUNDLE TRUE)

eacp_set_gui_subsystem(Emulator)
set_default_target_setting(Emulator)

# The debugger overlay (F12): its windows are Dear ImGui through imgui-eacp.
find_package(imgui-eacp REQUIRED)
target_sources(Emulator PRIVATE
        Debugger/DebuggerOverlay.cpp
        Debugger/DebuggerOverlay.h
        Debugger/DebuggerView.cpp
        Debugger/DebuggerView.h)
target_link_libraries(Emulator PRIVATE imgui-eacp)

# The CRT pass, compiled for the platform's backend at build time and embedded.
eacp_add_precompiled_shaders(Emulator
        SOURCES CrtShaderSet.cpp CrtShader.cpp)
