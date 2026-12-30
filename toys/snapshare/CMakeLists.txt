set(SNAPSHARE_PROJECT harbour-sailtoys-snapshare)

add_library(snapshare_core STATIC
    src/common/SnapShareConstants.h
    src/common/PhotoWatcher.h
    src/common/PhotoWatcher.cpp
)

target_include_directories(snapshare_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/common"
)

target_link_libraries(snapshare_core PUBLIC
    Qt5::Core
    Qt5::Gui
)

target_compile_options(snapshare_core PRIVATE
    -Wall
    -Wextra
    -fstack-protector-strong
)
target_compile_definitions(snapshare_core PRIVATE
    $<$<NOT:$<CONFIG:Debug>>:_FORTIFY_SOURCE=2>
)

add_executable(${SNAPSHARE_PROJECT}-daemon
    src/daemon/OverlayController.h
    src/daemon/OverlayController.cpp
    src/daemon/daemon_main.cpp
)

target_include_directories(${SNAPSHARE_PROJECT}-daemon PRIVATE
    ${Qt5Gui_PRIVATE_INCLUDE_DIRS}
)

target_link_libraries(${SNAPSHARE_PROJECT}-daemon PRIVATE
    snapshare_core
    Qt5::Qml
    Qt5::Quick
    Qt5::DBus
)

target_compile_options(${SNAPSHARE_PROJECT}-daemon PRIVATE
    -Wall
    -Wextra
    -fPIE
    -fstack-protector-strong
)
target_compile_definitions(${SNAPSHARE_PROJECT}-daemon PRIVATE
    SNAPSHARE_DATADIR="${CMAKE_INSTALL_FULL_DATAROOTDIR}/${SNAPSHARE_PROJECT}"
    $<$<NOT:$<CONFIG:Debug>>:_FORTIFY_SOURCE=2>
)
target_link_options(${SNAPSHARE_PROJECT}-daemon PRIVATE
    -pie
    -Wl,-z,relro,-z,now
    -Wl,-z,noexecstack
)

add_executable(${SNAPSHARE_PROJECT}
    src/app/AppController.h
    src/app/AppController.cpp
    src/app/main.cpp
)

target_include_directories(${SNAPSHARE_PROJECT} PRIVATE
    ${SAILFISH_INCLUDE_DIRS}
)

target_link_libraries(${SNAPSHARE_PROJECT} PRIVATE
    snapshare_core
    Qt5::Qml
    Qt5::Quick
    Qt5::DBus
    ${SAILFISH_LDFLAGS}
)

target_compile_options(${SNAPSHARE_PROJECT} PRIVATE
    -Wall
    -Wextra
    -fstack-protector-strong
)
target_compile_definitions(${SNAPSHARE_PROJECT} PRIVATE
    $<$<CONFIG:Debug>:QT_QML_DEBUG>
    $<$<NOT:$<CONFIG:Debug>>:_FORTIFY_SOURCE=2>
)
target_link_options(${SNAPSHARE_PROJECT} PRIVATE
    -Wl,-z,relro,-z,now
    -Wl,-z,noexecstack
)

install(TARGETS ${SNAPSHARE_PROJECT} ${SNAPSHARE_PROJECT}-daemon
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY qml
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/${SNAPSHARE_PROJECT}
)
install(FILES ${SNAPSHARE_PROJECT}.desktop
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications
)
install(FILES systemd/${SNAPSHARE_PROJECT}-daemon.service
    DESTINATION lib/systemd/user
)
foreach(_icon_size 86x86 108x108 128x128 172x172)
    install(FILES icons/${_icon_size}/${SNAPSHARE_PROJECT}.png
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/${_icon_size}/apps
    )
endforeach()
