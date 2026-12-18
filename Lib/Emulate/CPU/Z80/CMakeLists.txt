add_library(emulate-z80 INTERFACE)

target_sources(emulate-z80 INTERFACE
        FILE_SET HEADERS
        BASE_DIRS ${CMAKE_CURRENT_LIST_DIR}/../../..
        FILES
            Z80.h
            Z80Bus.h
            Z80Registers.h
            Z80Tables.h)

target_compile_features(emulate-z80 INTERFACE cxx_std_20)
