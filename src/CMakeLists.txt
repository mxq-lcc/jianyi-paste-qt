include(../cmake/WinDeployQtIfMissing.cmake)

add_library(jianyi_desktop STATIC
    core/configmanager.h
    services/libraryservice.h
    services/snapshotwriter.h
    services/clipboardservice.h
    services/historyrepository.h
    services/exchangeservice.h
    services/modelservice.h
    managers/orbitmanager.h
    managers/thememanager.h
    platform/singleinstance.h
    platform/desktop.h
    widgets/framelesstitlebar.h
    widgets/mainwindow.h
    widgets/workarea.h
    widgets/entrylist.h
    widgets/entrydialogs.h
    widgets/ballwindow.h
    widgets/quickwindow.h
    widgets/pages/librarypage.h
    widgets/pages/exchangepage.h
    widgets/pages/settingspage.h
    widgets/pages/aipage.h
    core/configmanager.cpp
    core/entry.cpp
    utils/template.cpp
    services/libraryservice.cpp
    services/snapshotwriter.cpp
    services/clipboardservice.cpp
    services/historyrepository.cpp
    services/historysearch.cpp
    services/exchangeservice.cpp
    services/modelservice.cpp
    managers/orbitmanager.cpp
    managers/thememanager.cpp
    platform/singleinstance.cpp
    platform/desktop.cpp
    widgets/framelesstitlebar.cpp
    widgets/mainwindow.cpp
    widgets/entrylist.cpp
    widgets/entrydialogs.cpp
    widgets/ballwindow.cpp
    widgets/quickwindow.cpp
    widgets/pages/librarypage.cpp
    widgets/pages/exchangepage.cpp
    widgets/pages/settingspage.cpp
    widgets/pages/aipage.cpp
)
target_include_directories(jianyi_desktop PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(jianyi_desktop PUBLIC Qt6::Widgets Qt6::Network Qt6::Svg)
target_link_libraries(jianyi_desktop PRIVATE Qt6::Concurrent Qt6::Sql QXlsx::QXlsx yaml-cpp::yaml-cpp)
if(WIN32)
    target_sources(jianyi_desktop PRIVATE platform/win/autostart_win.cpp)
    target_link_libraries(jianyi_desktop PRIVATE user32 crypt32)
    set(icon ../resources/orbit.rc)
else()
    target_sources(jianyi_desktop PRIVATE platform/stub/autostart_stub.cpp)
endif()

qt_add_executable(JianYiOrbitPaste WIN32 app/main.cpp ../resources/resources.qrc ${icon})
target_compile_definitions(JianYiOrbitPaste PRIVATE JIANYI_APP_VERSION="${PROJECT_VERSION}")
if(WIN32)
    target_compile_definitions(JianYiOrbitPaste PRIVATE
        "JIANYI_FILE_VERSION=${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},0")
endif()
target_link_libraries(JianYiOrbitPaste PRIVATE jianyi_desktop)
jianyi_windeployqt(JianYiOrbitPaste)
