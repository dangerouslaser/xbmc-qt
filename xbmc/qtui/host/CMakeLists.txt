# Qt Quick host: a standalone target so that moc only runs over these sources.
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick)
find_package(Qt6 QUIET COMPONENTS GuiPrivate)
find_package(PkgConfig REQUIRED)
pkg_check_modules(QTUI_EGL REQUIRED IMPORTED_TARGET egl glesv2)

qt_add_plugin(qtuiplatform STATIC CLASS_NAME KodiQtUiPlatformPlugin PLUGIN_TYPE platforms)
target_sources(qtuiplatform PRIVATE QtUiPlatform.cpp QtUiPlatform.h)
set_target_properties(qtuiplatform PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(qtuiplatform PRIVATE QT_NO_KEYWORDS)
target_link_libraries(qtuiplatform PRIVATE Qt6::Core Qt6::Gui Qt6::GuiPrivate PkgConfig::QTUI_EGL)

add_library(qtuihost STATIC QtUiHost.cpp QtUiHost.h)
set_target_properties(qtuihost PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_STANDARD 20)
target_compile_definitions(qtuihost PRIVATE QT_NO_KEYWORDS)
target_include_directories(qtuihost PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(qtuihost PRIVATE qtuiplatform Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick
                                       PkgConfig::QTUI_EGL)
