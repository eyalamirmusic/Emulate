if (NOT COMMAND nano_add_executable)
    find_package(NanoTest REQUIRED)
endif ()

include(${CMAKE_CURRENT_LIST_DIR}/DownloadTestPrograms.cmake)

set(testProgramDirectory "${CMAKE_CURRENT_BINARY_DIR}/TestPrograms")
emulate_download_m6809_vectors("${testProgramDirectory}")
emulate_download_m6809_programs("${testProgramDirectory}")

set(emulateLibDirectory "${CMAKE_CURRENT_LIST_DIR}/../../Lib")

function(emulate_add_m6809_tests target)
    nano_add_executable(${target} ${ARGN})

    target_include_directories(${target} PRIVATE ${emulateLibDirectory})
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PRIVATE
            EMULATE_M6809_TEST_PROGRAMS="${testProgramDirectory}"
            EMULATE_M6809_TEST_VECTORS="${testProgramDirectory}/vectors")
endfunction()

emulate_add_m6809_tests(M6809Tests
        SOURCES
            InstructionTests.cpp
            IndexedTests.cpp
            InterruptTests.cpp
            ProgramTests.cpp)

# 315 files of 1000 vectors each: a few seconds in Release, so its own
# executable with a longer timeout.
emulate_add_m6809_tests(M6809SingleStepTests
        SOURCES SingleStepTests.cpp
        PROPERTIES TIMEOUT 1200)
