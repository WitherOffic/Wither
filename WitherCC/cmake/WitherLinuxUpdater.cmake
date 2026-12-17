if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR CMAKE_CROSSCOMPILING OR
   NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64)$")
    message(FATAL_ERROR "Production Linux updater requires native Linux x64")
endif()
if(NOT WITHER_CC_UPDATE_FEED STREQUAL "https://witherlauncher.top/updates/linux-x64/stable.json")
    message(FATAL_ERROR "Linux release requires the exact stable HTTPS updater feed")
endif()
if(WITHER_CC_RELEASE_VERSION STREQUAL "")
    message(FATAL_ERROR "Linux production updater requires an explicit release version")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(_wither_linux_openssl NAMES openssl REQUIRED)
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/../tools/Verify-Linux-ProductionPin.py"
            "${CMAKE_CURRENT_LIST_DIR}/linux-production-updater-pin.sha256"
            "${WITHER_CC_UPDATE_KEY_HEX}" "${_wither_linux_openssl}"
    RESULT_VARIABLE _wither_linux_pin_result
    ERROR_VARIABLE _wither_linux_pin_error)
if(NOT _wither_linux_pin_result STREQUAL "0")
    message(FATAL_ERROR "Linux release updater pin validation failed: ${_wither_linux_pin_error}")
endif()
