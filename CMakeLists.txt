cmake_minimum_required(VERSION 3.24)

project(olivetools VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" ON)
option(ENABLE_QT "Use Qt6 functionality" ON)
option(BUILD_TESTS "Build standalone protocol unit tests" OFF)

# Standalone pure-C++ protocol helper library (testable without OBS/Qt)
add_library(olivetools_protocol STATIC
    src/core/bili_protocol.hpp
    src/core/bili_protocol.cpp
    src/third_party/qrcodegen/qrcodegen.hpp
    src/third_party/qrcodegen/qrcodegen.cpp
)
target_include_directories(olivetools_protocol PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/qrcodegen
)

if(BUILD_TESTS)
    enable_testing()
    add_executable(olivetools_tests
        tests/test_bili_protocol.cpp
    )
    target_link_libraries(olivetools_tests PRIVATE olivetools_protocol)
    add_test(NAME bili_protocol_tests COMMAND olivetools_tests)
endif()

# Main OBS Studio plugin target
option(BUILD_OBS_PLUGIN "Build the OBS Studio plugin binary" ON)
set(OBS_INCLUDE_DIRS "" CACHE STRING "Manual include directories for libobs and obs-frontend-api")
set(OBS_LIBRARIES "" CACHE STRING "Manual libraries for libobs and obs-frontend-api")

if(BUILD_OBS_PLUGIN)
    if(OBS_INCLUDE_DIRS AND OBS_LIBRARIES)
        message(STATUS "Using manual OBS SDK: includes=${OBS_INCLUDE_DIRS}, libs=${OBS_LIBRARIES}")
    else()
        find_package(libobs REQUIRED)
        find_package(obs-frontend-api REQUIRED)
    endif()
    find_package(Qt6 REQUIRED COMPONENTS Core Widgets Network)

    add_library(${CMAKE_PROJECT_NAME} MODULE
        src/plugin-main.cpp
        src/core/models.hpp
        src/core/bili_api_client.hpp
        src/core/bili_api_client.cpp
        src/core/config_store.hpp
        src/core/config_store.cpp
        src/core/auth_service.hpp
        src/core/auth_service.cpp
        src/core/user_service.hpp
        src/core/user_service.cpp
        src/core/live_service.hpp
        src/core/live_service.cpp
        src/core/obs_stream_bridge.hpp
        src/core/obs_stream_bridge.cpp
        src/ui/qr_code_renderer.hpp
        src/ui/qr_code_renderer.cpp
        src/ui/qr_login_dialog.hpp
        src/ui/qr_login_dialog.cpp
        src/ui/face_verify_dialog.hpp
        src/ui/face_verify_dialog.cpp
        src/ui/account_dialog.hpp
        src/ui/account_dialog.cpp
        src/ui/cover_crop_widget.hpp
        src/ui/cover_crop_widget.cpp
        src/ui/cover_manager_dialog.hpp
        src/ui/cover_manager_dialog.cpp
        src/ui/room_settings_dialog.hpp
        src/ui/room_settings_dialog.cpp
        src/ui/bili_live_dock.hpp
        src/ui/bili_live_dock.cpp
    )

    target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${OBS_INCLUDE_DIRS}
    )

    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
        OLIVETOOLS_VERSION="${CMAKE_PROJECT_VERSION}"
    )

    if(OBS_INCLUDE_DIRS AND OBS_LIBRARIES)
        target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE
            olivetools_protocol
            ${OBS_LIBRARIES}
            Qt6::Core
            Qt6::Widgets
            Qt6::Network
        )
    else()
        target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE
            olivetools_protocol
            OBS::libobs
            OBS::obs-frontend-api
            Qt6::Core
            Qt6::Widgets
            Qt6::Network
        )
    endif()

    if(WIN32)
        target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE winhttp)
    endif()

    set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES
        PREFIX ""
        OUTPUT_NAME "olivetools"
    )

    if(MSVC)
        target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE /W4 /utf-8)
        target_compile_options(olivetools_protocol PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE -Wall -Wextra)
        target_compile_options(olivetools_protocol PRIVATE -Wall -Wextra)
    endif()

    # Install rules matching OBS Studio 28+ modern plugin layout
    if(WIN32)
        install(TARGETS ${CMAKE_PROJECT_NAME}
            LIBRARY DESTINATION "${CMAKE_PROJECT_NAME}/bin/64bit"
            RUNTIME DESTINATION "${CMAKE_PROJECT_NAME}/bin/64bit"
        )
        install(DIRECTORY data/
            DESTINATION "${CMAKE_PROJECT_NAME}/data"
        )
    elseif(APPLE)
        set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES
            BUNDLE TRUE
            BUNDLE_EXTENSION "plugin"
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/macos/Info.plist.in"
        )
        install(TARGETS ${CMAKE_PROJECT_NAME}
            LIBRARY DESTINATION "."
            BUNDLE DESTINATION "."
        )
        install(DIRECTORY data/
            DESTINATION "${CMAKE_PROJECT_NAME}.plugin/Contents/Resources"
        )
    else()
        install(TARGETS ${CMAKE_PROJECT_NAME}
            LIBRARY DESTINATION "lib/obs-plugins"
        )
        install(DIRECTORY data/
            DESTINATION "share/obs/obs-plugins/${CMAKE_PROJECT_NAME}"
        )
    endif()
endif()
