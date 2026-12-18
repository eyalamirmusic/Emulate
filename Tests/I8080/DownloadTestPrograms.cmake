# The classic CP/M 8080 test programs are not part of this repository. They are
# fetched at configure time into the build tree, checked against known hashes,
# and the tests that need one skip when it is missing.
#
#   TST8080.COM  Microcosm Associates 8080/8085 CPU Diagnostic (1980), long
#                distributed freely in the CP/M user-group archives.
#   8080PRE.COM  Ian Bartholomew's preliminary test for his 8080 port of
#   8080EXM.COM  Frank Cringle's instruction exerciser (GNU GPL v2).
#   CPUTEST.COM  SuperSoft Associates Diagnostics II CPU test (1981), freely
#                circulated as part of the same archives.
#
# They are only downloaded and run, never redistributed by this project.

set(EMULATE_I8080_TEST_PROGRAM_URL
        "https://altairclone.com/downloads/cpu_tests"
        CACHE STRING "Where the CP/M 8080 test programs are downloaded from")

option(EMULATE_DOWNLOAD_I8080_TEST_PROGRAMS
        "Download the CP/M 8080 test programs the CPU tests run" ON)

function(emulate_download_i8080_test_programs directory)
    if (NOT EMULATE_DOWNLOAD_I8080_TEST_PROGRAMS)
        return()
    endif ()

    set(programs
            "TST8080.COM=9561c6fb6c99efe3de00eb77e4044fd102151058b39ac2d7bce10483838a08e7"
            "8080PRE.COM=18eb3c79cba42c0718f160be6a1853cb64cdce7aa47d65780189a57bdd98c4e0"
            "CPUTEST.COM=e61a9a75348c774486c2207080ea4effbf6c2367fdace31b0731081a4144030b"
            "8080EXM.COM=6e3286e11bb1a8f47b8ee1280b4a067be813193363e3223c99b0d21912f44aeb")

    foreach (entry IN LISTS programs)
        string(REPLACE "=" ";" entry "${entry}")
        list(GET entry 0 name)
        list(GET entry 1 expectedHash)
        set(path "${directory}/${name}")

        if (EXISTS "${path}")
            file(SHA256 "${path}" hash)

            if (hash STREQUAL expectedHash)
                continue()
            endif ()
        endif ()

        file(DOWNLOAD "${EMULATE_I8080_TEST_PROGRAM_URL}/${name}" "${path}"
                STATUS status
                TIMEOUT 30)
        list(GET status 0 code)

        if (code EQUAL 0)
            file(SHA256 "${path}" hash)
        endif ()

        if (NOT code EQUAL 0 OR NOT hash STREQUAL expectedHash)
            message(STATUS "Could not fetch ${name}; its I8080 test will skip")
            file(REMOVE "${path}")
        endif ()
    endforeach ()
endfunction()
