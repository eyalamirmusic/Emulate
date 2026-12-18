if (NOT COMMAND nano_add_executable)
    find_package(NanoTest REQUIRED)
endif ()

include(${CMAKE_CURRENT_LIST_DIR}/DownloadTestPrograms.cmake)

set(testProgramDirectory "${CMAKE_CURRENT_BINARY_DIR}/TestPrograms")
emulate_download_i8080_test_programs("${testProgramDirectory}")

set(emulateLibDirectory "${CMAKE_CURRENT_LIST_DIR}/../../Lib")

function(emulate_add_i8080_tests target)
    nano_add_executable(${target} ${ARGN})

    target_include_directories(${target} PRIVATE ${emulateLibDirectory})
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PRIVATE
            EMULATE_I8080_TEST_PROGRAMS="${testProgramDirectory}")
endfunction()

emulate_add_i8080_tests(I8080Tests
        SOURCES
            InstructionTests.cpp
            CpmProgramTests.cpp)

# 8080EXM runs for billions of instructions: a separate executable, labelled
# 'slow' so 'ctest -LE slow' leaves it out.
emulate_add_i8080_tests(I8080ExerciserTests
        SOURCES ExerciserTests.cpp
        PROPERTIES LABELS slow TIMEOUT 3600)
