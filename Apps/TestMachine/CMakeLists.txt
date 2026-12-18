# The test-pattern machine: a whole Emulate::Machine with no CPU, which the
# apps' smoke tests and the app tests run.
add_library(EmulateTestMachine STATIC
        TestPatternMachine.cpp
        TestPatternMachine.h
        TestTone.cpp
        TestTone.h)

target_include_directories(EmulateTestMachine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(EmulateTestMachine PUBLIC Emulate)
set_default_target_setting(EmulateTestMachine)
