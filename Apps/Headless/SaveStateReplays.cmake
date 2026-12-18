# Runs 120 frames saving the state after 50, then 70 frames from that state,
# and fails unless the second run's lines are the first run's last 70.
# MACHINE_ARGS (a list) picks the machine; empty runs the default one.

file(MAKE_DIRECTORY "${WORK_DIR}")
set(state "${WORK_DIR}/state.json")

execute_process(
        COMMAND "${HEADLESS}" ${MACHINE_ARGS}
        --frames 120 --save-at 50 --state-file "${state}"
        OUTPUT_VARIABLE fullRun
        RESULT_VARIABLE fullResult)

execute_process(
        COMMAND "${HEADLESS}" ${MACHINE_ARGS} --frames 70 --load "${state}"
        OUTPUT_VARIABLE resumedRun
        RESULT_VARIABLE resumedResult)

if (NOT fullResult EQUAL 0 OR NOT resumedResult EQUAL 0)
    message(FATAL_ERROR "Headless failed: ${fullResult}, ${resumedResult}")
endif ()

string(REPLACE "\n" ";" fullLines "${fullRun}")
string(REPLACE "\n" ";" resumedLines "${resumedRun}")
list(FILTER fullLines INCLUDE REGEX "^frame")
list(FILTER resumedLines INCLUDE REGEX "^frame")
list(SUBLIST fullLines 50 70 expectedLines)

if (NOT expectedLines STREQUAL resumedLines)
    message(FATAL_ERROR
            "A loaded state did not replay.\nExpected:\n${expectedLines}\n"
            "Got:\n${resumedLines}")
endif ()

list(LENGTH resumedLines count)

if (NOT count EQUAL 70)
    message(FATAL_ERROR "Expected 70 resumed frames, got ${count}")
endif ()
