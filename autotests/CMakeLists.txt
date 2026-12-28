ecm_add_test(windowtest.cpp
    TEST_NAME windowtest
    LINK_LIBRARIES merlonterminal_ui Qt6::Test
)
set_tests_properties(windowtest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;SHELL=/bin/sh")

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME translations COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/translations.py)
endif()
