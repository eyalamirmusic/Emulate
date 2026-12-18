# The debugger's side of the core, built into Emulate: the disassemblers,
# breakpoints and stepping (Debugger), and the interface drivers use to show
# their video hardware (DebugViews). Nothing here knows about a UI.
target_sources(Emulate PRIVATE
        Debugger.cpp
        DisassemblerText.cpp
        I8080Disassembler.cpp
        M6502Disassembler.cpp
        M6809Disassembler.cpp
        M68000Disassembler.cpp
        Z80Disassembler.cpp)
