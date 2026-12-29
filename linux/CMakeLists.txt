cmake_minimum_required(VERSION 3.16)
project(diswitch VERSION 1.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Network LinguistTools)
find_package(KF6GlobalAccel REQUIRED)

add_library(diswitch_core STATIC
    logic.cpp
    logic.h
    settings.cpp
    settings.h
    ddcutil.cpp
    ddcutil.h
)
target_include_directories(diswitch_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(diswitch_core PUBLIC Qt6::Core Qt6::Gui)

add_executable(diswitch
    main.cpp
    hotkey_bridge.h
    hotkey_bridge_kde.cpp
)
set(i18n_dir "${CMAKE_CURRENT_SOURCE_DIR}/../i18n")
target_include_directories(diswitch PRIVATE "${i18n_dir}")
file(GLOB catalogs CONFIGURE_DEPENDS "${i18n_dir}/diswitch_*.ts")
qt_add_translations(TARGETS diswitch TS_FILES ${catalogs} RESOURCE_PREFIX "/i18n")
target_link_libraries(diswitch PRIVATE
    diswitch_core
    Qt6::Widgets
    Qt6::Network
    KF6::GlobalAccel
)
target_compile_definitions(diswitch PRIVATE DISWITCH_VERSION="${PROJECT_VERSION}")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(diswitch PRIVATE -Wall -Wextra)
    target_compile_options(diswitch_core PRIVATE -Wall -Wextra)
endif()

option(DISWITCH_BUILD_TESTS "Build DiSwitch logic tests" OFF)
if(DISWITCH_BUILD_TESTS)
    enable_testing()
    add_executable(diswitch_tests tests/test_logic.cpp)
    target_link_libraries(diswitch_tests PRIVATE diswitch_core Qt6::Core)
    add_test(NAME diswitch_tests COMMAND diswitch_tests)
endif()
