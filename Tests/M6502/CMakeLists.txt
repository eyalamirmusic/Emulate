if (NOT COMMAND nano_add_executable)
    find_package(NanoTest REQUIRED)
endif ()

include(${CMAKE_CURRENT_LIST_DIR}/DownloadTestPrograms.cmake)

set(testProgramDirectory "${CMAKE_CURRENT_BINARY_DIR}/TestPrograms")
emulate_download_m6502_test_programs("${testProgramDirectory}")

set(singleStepDirectory "${CMAKE_CURRENT_BINARY_DIR}/SingleStepTests")
set(emulateLibDirectory "${CMAKE_CURRENT_LIST_DIR}/../../Lib")

function(emulate_add_m6502_tests target)
    nano_add_executable(${target} ${ARGN})

    target_include_directories(${target} PRIVATE ${emulateLibDirectory})
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PRIVATE
            EMULATE_M6502_TEST_PROGRAMS="${testProgramDirectory}"
            EMULATE_M6502_SINGLE_STEP_TESTS="${singleStepDirectory}")
endfunction()

# Hand-written instruction and interrupt tests, and Klaus Dormann's functional
# and decimal tests (a few seconds).
emulate_add_m6502_tests(M6502Tests
        SOURCES
            InstructionTests.cpp
            InterruptTests.cpp
            DormannTests.cpp)

# Tom Harte's SingleStepTests, downloaded at test time by a CTest fixture. The
# default run checks a subset covering every addressing mode, the stack and
# interrupt instructions, decimal mode and the unstable undocumented opcodes
# (about 90 MB); the 'slow' run checks all 256 opcodes (about 1 GB).
set(EMULATE_M6502_SINGLE_STEP_URL
        "https://raw.githubusercontent.com/SingleStepTests/65x02/2f6980a2d95757486c7bee24355c360e40e2a224/6502/v1"
        CACHE STRING "Where the 6502 SingleStepTests are downloaded from")

set(singleStepSubset
        00 02 08 1e 20 28 40 60 69 6b 6c 71 8b 91 93 9b 9d ab b1 cb d0 e9)

function(emulate_add_single_step_tests target group opcodes fixture)
    emulate_add_m6502_tests(${target}
            SOURCES SingleStepTests.cpp
            TARGETS Miro
            PROPERTIES FIXTURES_REQUIRED ${fixture} TIMEOUT 7200 ${ARGN})

    target_compile_definitions(${target} PRIVATE
            EMULATE_M6502_SINGLE_STEP_GROUP="${group}"
            EMULATE_M6502_SINGLE_STEP_OPCODES="${opcodes}")

    if (EMULATE_DOWNLOAD_M6502_TEST_PROGRAMS)
        string(REPLACE " " "," opcodeList "${opcodes}")

        add_test(NAME ${fixture}Download
                COMMAND ${CMAKE_COMMAND}
                    "-DDIRECTORY=${singleStepDirectory}"
                    "-DOPCODES=${opcodeList}"
                    "-DURL=${EMULATE_M6502_SINGLE_STEP_URL}"
                    -P ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/DownloadSingleStepTests.cmake)
        # Both fixtures write the same directory: never at the same time.
        set_tests_properties(${fixture}Download PROPERTIES
                FIXTURES_SETUP ${fixture}
                RESOURCE_LOCK M6502SingleStepFiles
                TIMEOUT 7200
                ${ARGN})
    endif ()
endfunction()

list(JOIN singleStepSubset " " subsetOpcodes)
emulate_add_single_step_tests(M6502SingleStepTests
        M6502SingleStep "${subsetOpcodes}" M6502SingleStepSubset)

emulate_add_single_step_tests(M6502SingleStepAllTests
        M6502SingleStepAll all M6502SingleStepAll LABELS slow)
