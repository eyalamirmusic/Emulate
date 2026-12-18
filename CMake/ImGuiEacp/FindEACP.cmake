# eacp, for imgui-eacp's find_package(EACP): already here.
#
# imgui-eacp's own module answers that with CPMAddPackage(NAME EACP ...), a
# second CPM package (CPM keys packages by name, and EACP is not this tree's
# eacp) whose add_subdirectory would fail on duplicate targets. This one is
# found first while Findimgui-eacp.cmake adds it, and only says eacp is in.

if (NOT TARGET eacp-core)
    message(FATAL_ERROR "FindEACP: eacp has to be added before imgui-eacp")
endif ()

set(EACP_FOUND TRUE)
