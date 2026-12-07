cmake_minimum_required(VERSION 3.21)
project(OsuTranslator VERSION 0.7.0 LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "osu! Translator requires Windows 11.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network Concurrent)

add_library(translator_components STATIC capture.cpp capture.h translator.cpp translator.h chat.cpp chat.h)
target_link_libraries(translator_components PUBLIC Qt6::Gui Qt6::Network PRIVATE user32 gdi32 runtimeobject)
target_compile_definitions(translator_components PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _WIN32_WINNT=0x0A00)

qt_add_executable(OsuTranslator WIN32 main.cpp overlay.cpp overlay.h regiondialog.cpp regiondialog.h)
qt_add_resources(OsuTranslator "app_icons"
        PREFIX "/icons"
        FILES
        moon.png
        moon.ico
        background.jpg
)

qt_add_resources(OsuTranslator "app_fonts"
        PREFIX "/fonts"
        FILES
        Exo2-Medium.ttf
)
target_link_libraries(OsuTranslator PRIVATE translator_components Qt6::Widgets Qt6::Concurrent)
set_target_properties(OsuTranslator PROPERTIES OUTPUT_NAME "osu! Translator")

include(CTest)
if(BUILD_TESTING)
    add_executable(component_tests tests/component_tests.cpp overlay.cpp overlay.h)
    target_link_libraries(component_tests PRIVATE translator_components Qt6::Widgets)
    target_include_directories(component_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME components COMMAND component_tests)
endif()

if(MSVC)
    target_compile_options(translator_components PRIVATE /utf-8)
    target_compile_options(OsuTranslator PRIVATE /utf-8)
    if(TARGET component_tests)
        target_compile_options(component_tests PRIVATE /utf-8)
    endif()
endif()
