# The Z80 instruction exercisers are not part of this repository. They are
# fetched at configure time into the build tree, checked against known hashes,
# and the tests that need one skip when it is missing.
#
#   ZEXDOC.COM  Frank Cringle's Z80 instruction exerciser (GNU GPL v2), the
#               variant that checks only the documented flags.
#   ZEXALL.COM  The same, checking every flag bit, undocumented ones too.
#
# They are only downloaded and run, never redistributed by this project. The
# URL pins a commit of a repository that carries the original binaries.

set(EMULATE_Z80_TEST_PROGRAM_URL
        "https://raw.githubusercontent.com/anotherlin/z80emu/1c418fa0d719abab9273131113defbe276101d95/testfiles"
        CACHE STRING "Where the CP/M Z80 test programs are downloaded from")

option(EMULATE_DOWNLOAD_Z80_TEST_PROGRAMS
        "Download the CP/M Z80 test programs the CPU tests run" ON)

function(emulate_download_z80_test_programs directory)
    if (NOT EMULATE_DOWNLOAD_Z80_TEST_PROGRAMS)
        return()
    endif ()

    # name=remote name=SHA256
    set(programs
            "ZEXDOC.COM=zexdoc.com=34923a7ed82285d3038b2d54bd64899e12173eebb61f9d07b4fc72e78af2ae8f"
            "ZEXALL.COM=zexall.com=6e2da55147a04f28d303d5da6a1e6b771557ac244653590a0f24a2d39c8537e8")

    foreach (entry IN LISTS programs)
        string(REPLACE "=" ";" entry "${entry}")
        list(GET entry 0 name)
        list(GET entry 1 remoteName)
        list(GET entry 2 expectedHash)
        set(path "${directory}/${name}")

        if (EXISTS "${path}")
            file(SHA256 "${path}" hash)

            if (hash STREQUAL expectedHash)
                continue()
            endif ()
        endif ()

        file(DOWNLOAD "${EMULATE_Z80_TEST_PROGRAM_URL}/${remoteName}" "${path}"
                STATUS status
                TIMEOUT 30)
        list(GET status 0 code)

        if (code EQUAL 0)
            file(SHA256 "${path}" hash)
        endif ()

        if (NOT code EQUAL 0 OR NOT hash STREQUAL expectedHash)
            message(STATUS "Could not fetch ${name}; its Z80 test will skip")
            file(REMOVE "${path}")
        endif ()
    endforeach ()
endfunction()

# Patrik Rak's Z80 test suite (MIT licence), ZX Spectrum tape images whose
# CRCs were taken from a real Zilog Z80. Beyond what ZEXALL covers, it checks
# MEMPTR through BIT n,(HL) and the SCF/CCF flags after every instruction.

set(EMULATE_Z80TEST_ARCHIVE_URL
        "https://github.com/raxoft/z80test/releases/download/v1.2a/z80test-1.2a.zip"
        CACHE STRING "Where Patrik Rak's Z80 test suite is downloaded from")

function(emulate_download_z80test_suite directory)
    if (NOT EMULATE_DOWNLOAD_Z80_TEST_PROGRAMS)
        return()
    endif ()

    set(expectedHash "7df0443d703e6b3114ea04b4cdef3e13b91421c62e37185c1036d06864cacbaf")
    set(archive "${directory}/z80test-1.2a.zip")

    if (EXISTS "${directory}/z80test/z80full.tap")
        return()
    endif ()

    file(DOWNLOAD "${EMULATE_Z80TEST_ARCHIVE_URL}" "${archive}"
            EXPECTED_HASH SHA256=${expectedHash}
            STATUS status
            TIMEOUT 30)
    list(GET status 0 code)

    if (NOT code EQUAL 0)
        message(STATUS "Could not fetch z80test; its Z80 tests will skip")
        file(REMOVE "${archive}")
        return()
    endif ()

    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${directory}/extract"
            PATTERNS "*.tap")
    file(GLOB tapes "${directory}/extract/*/*.tap")
    file(MAKE_DIRECTORY "${directory}/z80test")
    file(COPY ${tapes} DESTINATION "${directory}/z80test")
    file(REMOVE_RECURSE "${directory}/extract")
    file(REMOVE "${archive}")
endfunction()
