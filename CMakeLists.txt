cmake_minimum_required(VERSION 3.16)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" _raw_app_version)
string(STRIP "${_raw_app_version}" APP_VERSION)
if(NOT APP_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "Invalid VERSION '${APP_VERSION}': expected MAJOR.MINOR.PATCH")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/VERSION"
)

project(harbour-sailtoys VERSION "${APP_VERSION}" LANGUAGES C CXX)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/AppVersion.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/AppVersion.h"
    @ONLY
)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

option(BUILD_TESTING "Build unit tests" OFF)

include(GNUInstallDirs)
include(FindPkgConfig)

find_package(Qt5 COMPONENTS
    Core
    DBus
    Gui
    Qml
    Quick
    REQUIRED
)

pkg_search_module(SAILFISH REQUIRED sailfishapp)

add_library(sailtoys_core STATIC
    src/ServiceUnit.h
    src/ServiceModel.h
    src/ServiceModel.cpp
    src/SystemdUserManager.h
    src/SystemdUserManager.cpp
)

target_include_directories(sailtoys_core PUBLIC
    ${CMAKE_CURRENT_BINARY_DIR}/generated
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(sailtoys_core PUBLIC
    Qt5::Core
    Qt5::DBus
    Qt5::Gui
    Qt5::Qml
    Qt5::Quick
)

target_compile_options(sailtoys_core PRIVATE
    -Wall
    -Wextra
    -fstack-protector-strong
)
target_compile_definitions(sailtoys_core PRIVATE
    $<$<NOT:$<CONFIG:Debug>>:_FORTIFY_SOURCE=2>
)

add_executable(${PROJECT_NAME}
    src/main.cpp
)

target_compile_options(${PROJECT_NAME} PRIVATE
    -Wall
    -Wextra
    -fstack-protector-strong
)
target_compile_definitions(${PROJECT_NAME} PRIVATE
    $<$<CONFIG:Debug>:QT_QML_DEBUG>
    $<$<NOT:$<CONFIG:Debug>>:_FORTIFY_SOURCE=2>
)
target_link_options(${PROJECT_NAME} PRIVATE
    -Wl,-z,relro,-z,now
    -Wl,-z,noexecstack
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${SAILFISH_INCLUDE_DIRS}
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    sailtoys_core
    ${SAILFISH_LDFLAGS}
)

install(TARGETS ${PROJECT_NAME}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY qml
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/${PROJECT_NAME}
)
install(FILES ${PROJECT_NAME}.desktop
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications
)
install(FILES LICENSE
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/${PROJECT_NAME}
)
foreach(_icon_size 86x86 108x108 128x128 172x172)
    install(FILES icons/${_icon_size}/${PROJECT_NAME}.png
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/${_icon_size}/apps
    )
endforeach()

add_subdirectory(toys/snapshare)

if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()
