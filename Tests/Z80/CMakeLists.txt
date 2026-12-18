if (NOT COMMAND nano_add_executable)
    find_package(NanoTest REQUIRED)
endif ()

include(${CMAKE_CURRENT_LIST_DIR}/DownloadTestPrograms.cmake)

set(testProgramDirectory "${CMAKE_CURRENT_BINARY_DIR}/TestPrograms")
emulate_download_z80_test_programs("${testProgramDirectory}")
emulate_download_z80test_suite("${testProgramDirectory}")

set(emulateLibDirectory "${CMAKE_CURRENT_LIST_DIR}/../../Lib")

function(emulate_add_z80_tests target)
    nano_add_executable(${target} ${ARGN})

    target_include_directories(${target} PRIVATE ${emulateLibDirectory})
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PRIVATE
            EMULATE_Z80_TEST_PROGRAMS="${testProgramDirectory}")
endfunction()

emulate_add_z80_tests(Z80Tests
        SOURCES
            InstructionTests.cpp
            InterruptTests.cpp)

# ZEXDOC checks the documented flags of every instruction group; it runs for
# billions of states, so it has its own executable and a long timeout.
emulate_add_z80_tests(Z80ZexdocTests
        SOURCES ZexdocTests.cpp
        PROPERTIES TIMEOUT 3600)

# ZEXALL does the same with every flag bit: labelled 'slow' so
# 'ctest -LE slow' leaves it out.
emulate_add_z80_tests(Z80ZexallTests
        SOURCES ZexallTests.cpp
        PROPERTIES LABELS slow TIMEOUT 3600)

# Patrik Rak's z80test: z80full, z80memptr and z80ccf, also 'slow'.
emulate_add_z80_tests(Z80TestSuiteTests
        SOURCES Z80TestSuiteTests.cpp
        PROPERTIES LABELS slow TIMEOUT 3600)
