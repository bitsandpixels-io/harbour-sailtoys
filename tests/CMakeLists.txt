cmake_minimum_required(VERSION 3.16)

find_package(Qt5 COMPONENTS Test REQUIRED)

add_executable(tst_systemdmanager
    unit/tst_systemdmanager.cpp
)

target_link_libraries(tst_systemdmanager PRIVATE
    sailtoys_core
    Qt5::Test
)

add_test(NAME tst_systemdmanager COMMAND tst_systemdmanager)
set_tests_properties(tst_systemdmanager PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=minimal"
)
