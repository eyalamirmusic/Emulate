add_library(emulate-m6502 INTERFACE)

target_sources(emulate-m6502 INTERFACE
        FILE_SET HEADERS
        BASE_DIRS ${CMAKE_CURRENT_LIST_DIR}/../../..
        FILES
            M6502.h
            M6502Bus.h
            M6502Registers.h)

target_compile_features(emulate-m6502 INTERFACE cxx_std_20)
