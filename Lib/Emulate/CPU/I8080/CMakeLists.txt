add_library(emulate-i8080 INTERFACE)

target_sources(emulate-i8080 INTERFACE
        FILE_SET HEADERS
        BASE_DIRS ${CMAKE_CURRENT_LIST_DIR}/../../..
        FILES
            I8080.h
            I8080Bus.h
            I8080Registers.h
            I8080Tables.h)

target_compile_features(emulate-i8080 INTERFACE cxx_std_20)
