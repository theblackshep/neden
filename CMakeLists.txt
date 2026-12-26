cmake_minimum_required(VERSION 3.21)
project(neden LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB neden_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM neden_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(neden_core STATIC ${neden_sources})
target_include_directories(neden_core PUBLIC src)
target_link_libraries(neden_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
target_compile_options(neden_core PUBLIC -Wall -Wextra)

add_executable(neden src/main.cpp src/resources.qrc)
target_link_libraries(neden PRIVATE neden_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(neden_tests tests/neden_tests.cpp src/resources.qrc)
target_link_libraries(neden_tests PRIVATE neden_core Qt6::Test)
add_test(NAME neden_tests COMMAND neden_tests)
set_tests_properties(neden_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS neden RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/neden.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
# Omarchy links the icon it draws in the theme's colors into the user's
# scalable/apps, and leaves a file it finds there alone. The app's own icon
# goes beside it, so it shows whenever Omarchy draws none.
install(FILES share/neden.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps)
install(FILES share/omarchy/neden.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/neden)
install(PROGRAMS share/omarchy/neden-icon DESTINATION ${CMAKE_INSTALL_DATADIR}/neden)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/neden)
install(SCRIPT share/omarchy/setup.cmake)
