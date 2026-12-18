# Runs FRAMES frames of the machine MACHINE_ARGS (a list) picks and fails
# unless the SHA-1 of the frame lines Headless prints (every frame's picture
# and audio hash) is EXPECTED, and unless both the pictures and the audio
# change during the run. The expected value is the same on every build
# machine; a change to the machine's output changes it on purpose, and the
# failure prints the new one.

execute_process(
        COMMAND "${HEADLESS}" ${MACHINE_ARGS} --frames ${FRAMES}
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors
        RESULT_VARIABLE result)

if (NOT result EQUAL 0)
    message(FATAL_ERROR "Headless failed (${result}): ${errors}")
endif ()

string(REPLACE "\r" "" output "${output}")
string(REPLACE "\n" ";" lines "${output}")
list(FILTER lines INCLUDE REGEX "^frame")
list(LENGTH lines count)

if (NOT count EQUAL FRAMES)
    message(FATAL_ERROR "Expected ${FRAMES} frames, got ${count}")
endif ()

set(pictures)
set(sounds)

foreach (line IN LISTS lines)
    if (line MATCHES "video ([0-9a-fA-Fx]+) audio ([0-9a-fA-Fx]+)")
        list(APPEND pictures "${CMAKE_MATCH_1}")
        list(APPEND sounds "${CMAKE_MATCH_2}")
    endif ()
endforeach ()

list(REMOVE_DUPLICATES pictures)
list(REMOVE_DUPLICATES sounds)
list(LENGTH pictures distinctPictures)
list(LENGTH sounds distinctSounds)

if (distinctPictures LESS 2 OR distinctSounds LESS 2)
    message(FATAL_ERROR "The run did not change: ${distinctPictures} pictures, "
            "${distinctSounds} sounds")
endif ()

list(JOIN lines "\n" joined)
string(SHA1 hash "${joined}")
message(STATUS "${count} frames, ${distinctPictures} pictures, "
        "${distinctSounds} sounds, hash ${hash}")

if (NOT hash STREQUAL EXPECTED)
    list(GET lines -1 lastLine)
    message(FATAL_ERROR "The frame hashes changed: expected ${EXPECTED}, got "
            "${hash}\nLast frame: ${lastLine}")
endif ()
