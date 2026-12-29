add_executable(test_self_heating_compare
    test_self_heating_compare.cpp
    ${CMAKE_SOURCE_DIR}/tests/framework/ngspice_runner.cpp
    ${CMAKE_SOURCE_DIR}/tests/framework/comparator.cpp
)

target_link_directories(test_self_heating_compare PRIVATE ${NGSPICE_LIBRARY_DIRS})
target_link_libraries(test_self_heating_compare PRIVATE gtest_main neospice_lib ${NGSPICE_LIBRARIES})
target_include_directories(test_self_heating_compare PRIVATE
    ${CMAKE_SOURCE_DIR}/tests
    ${NGSPICE_INCLUDE_DIRS})

gtest_discover_tests(test_self_heating_compare)
