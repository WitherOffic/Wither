# Exercise the standard isolated server backup/restore fixture with a base
# that makes its archive and restore staging paths exceed Win32 MAX_PATH.
if(NOT CMAKE_HOST_WIN32 OR NOT IS_ABSOLUTE "${WITHER_EXE}" OR NOT EXISTS "${WITHER_EXE}" OR
   NOT IS_ABSOLUTE "${SCRATCH_ROOT}")
    message(FATAL_ERROR "Expected a Windows launcher binary and an absolute test directory")
endif()
file(MAKE_DIRECTORY "${SCRATCH_ROOT}")
file(REAL_PATH "${SCRATCH_ROOT}" scratch)
string(RANDOM LENGTH 16 ALPHABET "0123456789abcdef" nonce)
set(base "${scratch}/server-copies-${nonce}")
if(EXISTS "${base}" OR IS_SYMLINK "${base}")
    message(FATAL_ERROR "Test directory already exists")
endif()
string(LENGTH "${base}/tmp" current)
if(current LESS 215)
    math(EXPR count "215 - ${current}")
    string(REPEAT "x" "${count}" pad)
    set(tmp "${base}/${pad}/tmp")
else()
    set(tmp "${base}/tmp")
endif()
file(MAKE_DIRECTORY "${tmp}" "${base}/Roaming" "${base}/Local")
file(REAL_PATH "${base}" actual)
if(NOT actual STREQUAL base)
    message(FATAL_ERROR "Test directory redirected")
endif()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "TEMP=${tmp}" "TMP=${tmp}" "USERPROFILE=${base}"
        "APPDATA=${base}/Roaming" "LOCALAPPDATA=${base}/Local"
        "${WITHER_EXE}" --server-copies-ui-test
    RESULT_VARIABLE result TIMEOUT 26)
file(REAL_PATH "${base}" actual)
if(actual STREQUAL base AND NOT IS_SYMLINK "${base}")
    file(REMOVE_RECURSE "${base}")
endif()
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Server backup/restore on a long path failed: ${result}")
endif()
