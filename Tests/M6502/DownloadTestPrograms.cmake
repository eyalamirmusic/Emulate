# Klaus Dormann's 6502 test programs are not part of this repository. They are
# fetched at configure time into the build tree, checked against known hashes,
# and the tests that need one skip when it is missing.
#
#   6502_functional_test.bin  Every documented instruction and addressing mode,
#                             the binary published in Klaus Dormann's
#                             repository (load at 0000, start at 0400, success
#                             loops at 3469).
#   6502_decimal_test.bin     ADC and SBC in decimal mode over every operand
#                             pair and carry, checking A, N, V, Z and C. The
#                             upstream repository ships only its source; this
#                             is the build of it (load and start at 0200, done
#                             at 024B) carried by the Gopher2600 project.
#
# Both are GNU GPL v3. They are only downloaded and run, never redistributed by
# this project. The URLs pin commits.

option(EMULATE_DOWNLOAD_M6502_TEST_PROGRAMS
        "Download the 6502 test programs and SingleStepTests the CPU tests run" ON)

set(EMULATE_M6502_FUNCTIONAL_TEST_URL
        "https://raw.githubusercontent.com/Klaus2m5/6502_65C02_functional_tests/7954e2dbb49c469ea286070bf46cdd71aeb29e4b/bin_files/6502_functional_test.bin"
        CACHE STRING "Where Klaus Dormann's 6502 functional test is downloaded from")

set(EMULATE_M6502_DECIMAL_TEST_URL
        "https://raw.githubusercontent.com/JetSetIlly/Gopher2600/ad4c8d52bc797dff10d2a2c8e95a0de679235fa2/hardware/cpu/tests/klaus2m5/decimal_mode/6502_decimal_test.bin"
        CACHE STRING "Where Klaus Dormann's 6502 decimal test is downloaded from")

function(emulate_download_m6502_test_programs directory)
    if (NOT EMULATE_DOWNLOAD_M6502_TEST_PROGRAMS)
        return()
    endif ()

    # name|URL|SHA256
    set(programs
            "6502_functional_test.bin|${EMULATE_M6502_FUNCTIONAL_TEST_URL}|fa12bfc761e6f9057e4cc01a665a7b800ff01ae91f598af1e39a1201d01953fd"
            "6502_decimal_test.bin|${EMULATE_M6502_DECIMAL_TEST_URL}|03798ab778456cc350044fdbe28b4078278648892712b994cdbdda09018674e7")

    foreach (entry IN LISTS programs)
        string(REPLACE "|" ";" entry "${entry}")
        list(GET entry 0 name)
        list(GET entry 1 url)
        list(GET entry 2 expectedHash)
        set(path "${directory}/${name}")

        if (EXISTS "${path}")
            file(SHA256 "${path}" hash)

            if (hash STREQUAL expectedHash)
                continue()
            endif ()
        endif ()

        file(DOWNLOAD "${url}" "${path}"
                STATUS status
                TIMEOUT 30)
        list(GET status 0 code)

        if (code EQUAL 0)
            file(SHA256 "${path}" hash)
        endif ()

        if (NOT code EQUAL 0 OR NOT hash STREQUAL expectedHash)
            message(STATUS "Could not fetch ${name}; its M6502 test will skip")
            file(REMOVE "${path}")
        endif ()
    endforeach ()
endfunction()
