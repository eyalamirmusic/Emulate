# The command line and the CRT presets it names, apart from the app so the
# tests can read command lines without a window.
add_library(EmulatorCommandLine STATIC
        CommandLine.cpp
        CommandLine.h
        CrtPresets.cpp
        CrtPresets.h)

target_include_directories(EmulatorCommandLine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(EmulatorCommandLine PUBLIC EmulateMachineList eacp-core)
set_default_target_setting(EmulatorCommandLine)

eacp_add_app(Emulator
        Main.cpp
        AudioOutput.cpp
        AudioOutput.h
        Controls.cpp
        Controls.h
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
        EmulatorCommandLine AudioSync eacp-sprites MakeASound)
set_target_properties(Emulator PROPERTIES MACOSX_BUNDLE TRUE)

eacp_set_gui_subsystem(Emulator)
set_default_target_setting(Emulator)

# The debugger overlay (F12): its windows are Dear ImGui through imgui-eacp.
find_package(imgui-eacp REQUIRED)
target_sources(Emulator PRIVATE
        Debugger/DebugBridge.cpp
        Debugger/DebugBridge.h
        Debugger/DebuggerOverlay.cpp
        Debugger/DebuggerOverlay.h
        Debugger/DebuggerView.cpp
        Debugger/DebuggerView.h
        Debugger/DebugSnapshot.h)
target_link_libraries(Emulator PRIVATE imgui-eacp)

# The CRT pass, compiled for the platform's backend at build time and embedded.
eacp_add_precompiled_shaders(Emulator
        SOURCES CrtShaderSet.cpp CrtShader.cpp)
