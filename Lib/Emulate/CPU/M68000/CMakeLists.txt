add_library(emulate-m68000 INTERFACE)

target_sources(emulate-m68000 INTERFACE
        FILE_SET HEADERS
        BASE_DIRS ${CMAKE_CURRENT_LIST_DIR}/../../..
        FILES
            M68000.h
            M68000Bus.h
            M68000Registers.h
            M68000Tables.h)

target_compile_features(emulate-m68000 INTERFACE cxx_std_20)
