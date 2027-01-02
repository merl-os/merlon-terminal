# Everything but main(), so that the tests can use it too.
add_library(merlonterminal_ui STATIC
    command.cpp
    dockdrag.cpp
    frame.cpp
    page.cpp
    pane.cpp
    titlebar.cpp
    window.cpp
)
target_include_directories(merlonterminal_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(merlonterminal_ui PUBLIC
    Qt6::Widgets
    KF6::ColorScheme KF6::ConfigCore KF6::ConfigGui KF6::CoreAddons KF6::I18n KF6::Parts KF6::WidgetsAddons KF6::WindowSystem
)

add_executable(merlonterminal main.cpp)
target_link_libraries(merlonterminal PRIVATE merlonterminal_ui KF6::Crash KF6::IconThemes)
install(TARGETS merlonterminal ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
