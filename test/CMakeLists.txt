# Tests for vscpl2drv-nordpool (Linux and macOS).
#
# test-prices checks the parsers, market time and event coding.
# test-driver loads the built driver with dlopen and checks events and
# registers against fake-server.py, a local stand-in for the Nord Pool and
# ENTSO-E APIs (needs python3 3.9 or later; skipped without it).

if(WIN32)
    return()
endif()

add_executable(test-prices test-prices.cpp ${CMAKE_SOURCE_DIR}/src/prices.cpp)
target_include_directories(test-prices PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${VSCP_NLOHMANN_INCLUDE_DIR})
target_link_libraries(test-prices PRIVATE EXPAT::EXPAT)
add_test(NAME prices COMMAND test-prices)

add_executable(test-driver test-driver.cpp ${CMAKE_SOURCE_DIR}/src/prices.cpp)
target_include_directories(test-driver PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${VSCP_ROOT}/src/vscp/common
    ${VSCP_ROOT}/src/common
    ${VSCP_NLOHMANN_INCLUDE_DIR})
target_link_libraries(test-driver PRIVATE EXPAT::EXPAT Threads::Threads ${CMAKE_DL_LIBS})
add_dependencies(test-driver vscpl2drv-nordpool)

add_test(NAME driver
         COMMAND test-driver $<TARGET_FILE:vscpl2drv-nordpool> ${CMAKE_CURRENT_SOURCE_DIR}/fake-server.py)
set_tests_properties(driver PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
