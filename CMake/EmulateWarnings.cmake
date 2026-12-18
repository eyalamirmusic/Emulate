# Emulate's own targets -- the libraries, the apps and the test executables --
# compile at eacp's warning level (set_default_warnings_level: /W4, or -Wall
# -Wextra -Wpedantic, plus -Wshorten-64-to-32 under Clang). The packages CPM
# adds build on their own flags.
#
# One walk over the tree after it is defined rather than a call per target, so
# a target added later (a test suite through nano_add_executable, say) is
# covered without anyone remembering to ask. Targets that already called
# set_default_target_setting are left as they are.

function(emulate_set_warnings_in_directory dir)
    get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)

    foreach (target IN LISTS targets)
        get_target_property(type ${target} TYPE)

        if (NOT type MATCHES "^(STATIC|SHARED|MODULE|OBJECT)_LIBRARY$|^EXECUTABLE$")
            continue ()
        endif ()

        get_target_property(options ${target} COMPILE_OPTIONS)

        if (NOT options MATCHES "/W4|-Wall")
            set_default_warnings_level(${target})
        endif ()
    endforeach ()

    get_property(subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)

    foreach (subdir IN LISTS subdirs)
        get_property(subdir_binary DIRECTORY "${subdir}" PROPERTY BINARY_DIR)
        string(FIND "${subdir_binary}" "${dependency_dir}/" is_a_dependency)

        # CPM adds a package as a subdirectory of whichever directory asked for
        # it (imgui-eacp from the Emulator's), so the walk reaches them. As in
        # eacp_apply_pch, matching on the binary dir is what holds when
        # CPM_SOURCE_CACHE points inside the repository.
        if (NOT is_a_dependency EQUAL 0)
            emulate_set_warnings_in_directory("${subdir}")
        endif ()
    endforeach ()
endfunction()

function(emulate_set_warnings)
    set(dependency_dir "${FETCHCONTENT_BASE_DIR}")

    if (NOT dependency_dir)
        set(dependency_dir "${PROJECT_BINARY_DIR}/_deps")
    endif ()

    emulate_set_warnings_in_directory("${PROJECT_SOURCE_DIR}")
endfunction()
