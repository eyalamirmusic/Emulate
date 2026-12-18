include(CPM)

# imgui-eacp: Dear ImGui as an eacp GPUView, for the Emulator's debugger
# overlay. It brings Dear ImGui with it (its own FindImGui), and uses the eacp
# this tree already added: ImGuiEacp/FindEACP.cmake answers its
# find_package(EACP), so it goes first on the module path while it is added.
#
# Its root CMakeLists stops the configure on anything but Apple and Windows,
# from before eacp's GPU module built on Linux (Vulkan). There, only its
# library directory is added, after answering the two find_packages its root
# would have asked and defining the warnings target its library links.
#
# -DCPM_imgui-eacp_SOURCE=<path> uses a local checkout.

set(_emulateModulePath "${CMAKE_MODULE_PATH}")
list(INSERT CMAKE_MODULE_PATH 0 "${CMAKE_CURRENT_LIST_DIR}/ImGuiEacp")

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    CPMAddPackage(
            NAME imgui-eacp
            GITHUB_REPOSITORY eyalamirmusic/imgui-eacp
            GIT_TAG main
            DOWNLOAD_ONLY YES)

    if (imgui-eacp_ADDED AND NOT TARGET imgui-eacp)
        list(APPEND CMAKE_MODULE_PATH "${imgui-eacp_SOURCE_DIR}/CMake")
        find_package(EACP REQUIRED)
        find_package(ImGui REQUIRED)
        include("${imgui-eacp_SOURCE_DIR}/CMake/ImGuiEacpWarnings.cmake")
        add_subdirectory("${imgui-eacp_SOURCE_DIR}/Lib"
                "${imgui-eacp_BINARY_DIR}/Lib" EXCLUDE_FROM_ALL)
    endif ()
else ()
    # Its apps and tests turn themselves off when it is not the top-level
    # project, so this brings in one static library.
    CPMAddPackage(
            NAME imgui-eacp
            GITHUB_REPOSITORY eyalamirmusic/imgui-eacp
            GIT_TAG main
            EXCLUDE_FROM_ALL YES)
endif ()

set(CMAKE_MODULE_PATH "${_emulateModulePath}")
unset(_emulateModulePath)

if (TARGET imgui-eacp)
    set(imgui-eacp_FOUND TRUE)
endif ()
