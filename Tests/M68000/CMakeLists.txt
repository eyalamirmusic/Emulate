if (NOT COMMAND nano_add_executable)
    find_package(NanoTest REQUIRED)
endif ()

include(${CMAKE_CURRENT_LIST_DIR}/DownloadTestPrograms.cmake)

set(testProgramDirectory "${CMAKE_CURRENT_BINARY_DIR}/TestPrograms")
emulate_download_m68000_vectors("${testProgramDirectory}")

set(emulateLibDirectory "${CMAKE_CURRENT_LIST_DIR}/../../Lib")

function(emulate_add_m68000_tests target)
    nano_add_executable(${target} ${ARGN})

    target_include_directories(${target} PRIVATE ${emulateLibDirectory})
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PRIVATE
            EMULATE_M68000_TEST_VECTORS="${testProgramDirectory}/vectors")
endfunction()

emulate_add_m68000_tests(M68000Tests
        SOURCES InstructionTests.cpp ExceptionTests.cpp)

# One CTest entry per instruction file, so they run in parallel: each file
# is 8065 vectors of gzipped JSON.
emulate_add_m68000_tests(M68000SingleStepTests
        SOURCES SingleStepTests.cpp
        GROUP_BY CASE
        PROPERTIES TIMEOUT 600)

target_link_libraries(M68000SingleStepTests PRIVATE Miro)
