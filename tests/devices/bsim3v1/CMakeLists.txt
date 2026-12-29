add_executable(test_bsim3v1_compare
    test_bsim3v1_compare.cpp
    test_bsim3v1_device.cpp
    ${CMAKE_SOURCE_DIR}/tests/framework/ngspice_runner.cpp
    ${CMAKE_SOURCE_DIR}/tests/framework/comparator.cpp
)

target_link_directories(test_bsim3v1_compare PRIVATE ${NGSPICE_LIBRARY_DIRS})
target_link_libraries(test_bsim3v1_compare PRIVATE gtest_main neospice_lib ${NGSPICE_LIBRARIES})
target_include_directories(test_bsim3v1_compare PRIVATE
    ${CMAKE_SOURCE_DIR}/tests
    ${NGSPICE_INCLUDE_DIRS})
target_compile_definitions(test_bsim3v1_compare PRIVATE
    TEST_CIRCUITS_DIR="${CMAKE_SOURCE_DIR}/tests/circuits"
)

gtest_discover_tests(test_bsim3v1_compare)
