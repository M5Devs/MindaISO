# MindaISO-GUI - Qt Widgets frontend.
# Qt6 is preferred; Qt 5.15 LTS is supported as a fallback for older systems.
# Enabled with -DMINDAISO_BUILD_GUI=ON; the root CMakeLists disables it
# cleanly when neither Qt6::Widgets nor Qt5::Widgets is available.
find_package(QT NAMES Qt6 Qt5 QUIET COMPONENTS Widgets)
find_package(Qt6 QUIET COMPONENTS Widgets)
find_package(Qt5 QUIET COMPONENTS Widgets)
if(Qt6_FOUND)
    set(QT_VERSION_MAJOR 6)
    set(QT_VERSION ${Qt6_VERSION})
elseif(Qt5_FOUND)
    set(QT_VERSION_MAJOR 5)
    set(QT_VERSION ${Qt5_VERSION})
else()
    message(FATAL_ERROR "MindaISO-GUI requires Qt6 or Qt5 Widgets")
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

set(MINDAISO_GUI_SOURCES
    main.cpp
    MainWindow.cpp
    MainWindow.h
    InfoPanel.cpp
    InfoPanel.h
    ImageTreeView.cpp
    ImageTreeView.h
    LocalStorageView.cpp
    LocalStorageView.h
    Worker.cpp
    Worker.h
    FloppyDialog.cpp
    FloppyDialog.h
    BootSectorDialog.cpp
    BootSectorDialog.h
    MimeTypes.h
    UiUtils.h
    resources.qrc
)

if(WIN32)
    enable_language(RC)
endif()

if(QT_VERSION_MAJOR EQUAL 6)
    qt_add_executable(MindaISO-GUI ${MINDAISO_GUI_SOURCES})
else()
    add_executable(MindaISO-GUI ${MINDAISO_GUI_SOURCES})
endif()

target_include_directories(MindaISO-GUI PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(MindaISO-GUI PRIVATE
    mindaiso::mindaiso
    Qt${QT_VERSION_MAJOR}::Widgets
)
target_compile_features(MindaISO-GUI PRIVATE cxx_std_20)

if(WIN32 AND QT_VERSION_MAJOR EQUAL 5 AND TARGET Qt5::WinMain)
    target_link_libraries(MindaISO-GUI PRIVATE Qt5::WinMain)
endif()

if(WIN32)
    set(MINDAISO_GUI_ICO
        "${CMAKE_CURRENT_SOURCE_DIR}/../assets/mindaiso.ico")
    get_filename_component(MINDAISO_GUI_ICO
        "${MINDAISO_GUI_ICO}" ABSOLUTE)
    file(TO_CMAKE_PATH "${MINDAISO_GUI_ICO}" MINDAISO_GUI_ICO)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/mindaiso.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/mindaiso.rc" @ONLY)
    target_sources(MindaISO-GUI PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/mindaiso.rc")
endif()

if(APPLE)
    set(MINDAISO_GUI_ICON
        "${CMAKE_CURRENT_SOURCE_DIR}/../assets/mindaiso.icns")
    get_filename_component(MINDAISO_GUI_ICON
        "${MINDAISO_GUI_ICON}" ABSOLUTE)
    set_source_files_properties("${MINDAISO_GUI_ICON}" PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources")
    target_sources(MindaISO-GUI PRIVATE "${MINDAISO_GUI_ICON}")
    set_target_properties(MindaISO-GUI PROPERTIES
        MACOSX_BUNDLE_ICON_FILE "mindaiso.icns")
endif()

mindaiso_apply_common_flags(MindaISO-GUI)

if(QT_VERSION_MAJOR EQUAL 5 AND NOT MSVC)
    # Qt5's generated moc code contains casts that trip -Wuseless-cast.
    target_compile_options(MindaISO-GUI PRIVATE -Wno-useless-cast)
endif()

set_target_properties(MindaISO-GUI PROPERTIES
    OUTPUT_NAME "MindaISO-GUI"
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
)

install(TARGETS MindaISO-GUI
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        BUNDLE DESTINATION .)
