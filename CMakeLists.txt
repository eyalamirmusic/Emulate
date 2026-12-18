cmake_minimum_required(VERSION 3.31)

project(Emulate VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if (APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 20)
    set(CMAKE_XCODE_ATTRIBUTE_CLANG_LINK_OBJC_RUNTIME NO)
endif ()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMake")

# Before the dependencies are added, so their subtrees inherit it: nothing here
# or in them uses C++20 modules, and the scan only costs build time.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

option(EMULATE_BUILD_APPS "Build the emulator apps (Emulator, Headless)" ON)
option(EMULATE_BUILD_TESTS "Build the unit tests" ${PROJECT_IS_TOP_LEVEL})

# eacp first: MakeASound depends on eacp too, and CPM dedupes by package name,
# so this is the one copy both use.
find_package(eacp REQUIRED)

# The core (AudioSync's only dependency) and the device library (audio output).
find_package(MakeASound REQUIRED)

if (PROJECT_IS_TOP_LEVEL)
    eacp_default_setup()
endif ()

# Before Apps, which registers the headless runner's smoke test.
if (EMULATE_BUILD_TESTS)
    enable_testing()
endif ()

add_subdirectory(Lib)

if (EMULATE_BUILD_APPS)
    add_subdirectory(Apps)
endif ()

if (EMULATE_BUILD_TESTS)
    add_subdirectory(Tests)
endif ()

# Last, once every target of ours exists. Only for our own build: a project
# that fetches Emulate builds it on its own flags, as it does every package.
if (PROJECT_IS_TOP_LEVEL)
    include(EmulateWarnings)
    emulate_set_warnings()
endif ()
