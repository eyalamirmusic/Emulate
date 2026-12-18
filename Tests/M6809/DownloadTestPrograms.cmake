# The 6809 test programs and vectors are not part of this repository. They are
# fetched at configure time into the build tree, checked against known hashes,
# and the tests that need them skip when they are missing. They are only
# downloaded and run, never redistributed by this project.

option(EMULATE_DOWNLOAD_M6809_TEST_PROGRAMS
        "Download the 6809 test vectors and programs the CPU tests run" ON)

# Single-step vectors for the MC6809 in the SingleStepTests MOO format
# (github.com/neetandev/m6809; the data is MIT-0): 1000 random-state tests per
# opcode, with final registers, memory and cycle counts. Only the v1 folder
# of the pinned commit's archive is extracted.
set(EMULATE_M6809_VECTORS_ARCHIVE_URL
        "https://codeload.github.com/neetandev/m6809/tar.gz/9dd7b59284ecc2667268149dbad049e91e36cc9e"
        CACHE STRING "Where the MC6809 single-step vectors are downloaded from")

function(emulate_download_m6809_vectors directory)
    if (NOT EMULATE_DOWNLOAD_M6809_TEST_PROGRAMS)
        return()
    endif ()

    set(expectedHash "b8370d7593299fbe7bfdae0f0bf6894ba49412e360c25ee217383ec93dd584fe")
    set(marker "${directory}/vectors.sha256")

    if (EXISTS "${marker}")
        file(READ "${marker}" extractedHash)

        if (extractedHash STREQUAL expectedHash)
            return()
        endif ()
    endif ()

    set(archive "${directory}/m6809-vectors.tar.gz")
    file(DOWNLOAD "${EMULATE_M6809_VECTORS_ARCHIVE_URL}" "${archive}"
            STATUS status
            TIMEOUT 120)
    list(GET status 0 code)

    if (code EQUAL 0)
        file(SHA256 "${archive}" hash)
    endif ()

    if (NOT code EQUAL 0 OR NOT hash STREQUAL expectedHash)
        message(STATUS "Could not fetch the MC6809 vectors; their tests will skip")
        file(REMOVE "${archive}")
        return()
    endif ()

    set(staging "${directory}/staging")
    file(REMOVE_RECURSE "${staging}" "${directory}/vectors")
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${staging}"
            PATTERNS "*/v1/*.moo.gz")
    file(GLOB extracted LIST_DIRECTORIES true "${staging}/*/v1")

    if (extracted)
        file(RENAME "${extracted}" "${directory}/vectors")
        file(WRITE "${marker}" "${expectedHash}")
    endif ()

    file(REMOVE_RECURSE "${staging}")
    file(REMOVE "${archive}")
endfunction()

# The self-checking 6809 test programs of github.com/reyco2000/
# 6809_6309_code_tester (GNU GPL v3), as Motorola S-records: every documented
# instruction with its flags, the interrupt rules, and datasheet cycle counts
# measured through a small test device.
set(EMULATE_M6809_PROGRAM_URL
        "https://raw.githubusercontent.com/reyco2000/6809_6309_code_tester/f445da35665991ec00a7bfc3ab4ce36f4482687e/bin"
        CACHE STRING "Where the 6809 functional test programs are downloaded from")

function(emulate_download_m6809_programs directory)
    if (NOT EMULATE_DOWNLOAD_M6809_TEST_PROGRAMS)
        return()
    endif ()

    set(programs
            "6809_functional_test.s19=2e220a07f85c54f6fe1c7d11db32df240df756d2e81c74c4df0a9093eafebe18"
            "6809_interrupt_test.s19=d079d6837f58326e09d7ce32af8bcc5fa3010bcf338eebf07c0a9a2a1288ef7a"
            "6809_cycle_test.s19=8020b77c100d7ff828e52d62ccc15592f0c0f05f3360d6bc83891be5fd69c9bf")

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

        file(DOWNLOAD "${EMULATE_M6809_PROGRAM_URL}/${name}" "${path}"
                STATUS status
                TIMEOUT 30)
        list(GET status 0 code)

        if (code EQUAL 0)
            file(SHA256 "${path}" hash)
        endif ()

        if (NOT code EQUAL 0 OR NOT hash STREQUAL expectedHash)
            message(STATUS "Could not fetch ${name}; its M6809 test will skip")
            file(REMOVE "${path}")
        endif ()
    endforeach ()
endfunction()
