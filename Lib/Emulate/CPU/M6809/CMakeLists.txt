add_library(emulate-m6809 INTERFACE)

target_sources(emulate-m6809 INTERFACE
        FILE_SET HEADERS
        BASE_DIRS ${CMAKE_CURRENT_LIST_DIR}/../../..
        FILES
            M6809.h
            M6809Bus.h
            M6809Registers.h
            M6809Tables.h)

target_compile_features(emulate-m6809 INTERFACE cxx_std_20)
