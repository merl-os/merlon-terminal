cmake_minimum_required(VERSION 3.22)
project(merlonterminal VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ECM 6.16 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(ECMAddTests)
include(FeatureSummary)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Test)
find_package(KF6 6.33 REQUIRED COMPONENTS ColorScheme Config CoreAddons Crash I18n IconThemes Parts WidgetsAddons WindowSystem)

add_definitions(-DTRANSLATION_DOMAIN="merlonterminal")

add_subdirectory(src)
if(BUILD_TESTING)
    add_subdirectory(autotests)
endif()

ki18n_install(po)
configure_file(data/merlonterminal.desktop.in merlonterminal.desktop @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/merlonterminal.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES LICENSE DESTINATION ${KDE_INSTALL_DATADIR}/licenses/merlonterminal)

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)
