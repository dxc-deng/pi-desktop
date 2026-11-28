cmake_minimum_required(VERSION 3.21)

project(pi-desktop VERSION 0.1.0 LANGUAGES CXX RC)

set(PI_DESKTOP_VERSION_STRING "${PROJECT_VERSION}-beta.1" CACHE STRING "Human-readable version string embedded in app.rc")

# VS 2026 (cl 19.51+) emits /showIncludes in UTF-8 even under CP936 consoles,
# causing CMake's ENCODING AUTO probe to mis-decode it as "娉ㄦ剰: 鍖呭惈鏂囦欢:  ".
# Restore the true UTF-8 prefix so Ninja strips /showIncludes and records header deps.
if(MSVC AND CMAKE_GENERATOR MATCHES "^Ninja" AND CMAKE_CL_SHOWINCLUDES_PREFIX STREQUAL "娉ㄦ剰: 鍖呭惈鏂囦欢:  ")
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:  ")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT WIN32)
    message(FATAL_ERROR "pi-desktop only supports Windows.")
endif()

set(PI_DESKTOP_SOURCES
    src/main.cpp
    src/bridge.cpp
    src/bridge.h
    src/bridge_contract.h
    src/pi_session.cpp
    src/pi_session.h
    src/sessions_store.cpp
    src/sessions_store.h
    src/file_tree.cpp
    src/file_tree.h
    src/file_watch.cpp
    src/file_watch.h
    src/git_util.cpp
    src/git_util.h
    src/util.cpp
    src/util.h
    src/app.rc
)

add_executable(pi-desktop WIN32
    ${PI_DESKTOP_SOURCES}
)

target_include_directories(pi-desktop PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/include"
)

target_compile_definitions(pi-desktop PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    PI_DESKTOP_VERSION_STR="${PI_DESKTOP_VERSION_STRING}"
    PI_DESKTOP_VER_MAJOR=${PROJECT_VERSION_MAJOR}
    PI_DESKTOP_VER_MINOR=${PROJECT_VERSION_MINOR}
    PI_DESKTOP_VER_PATCH=${PROJECT_VERSION_PATCH}
)

if(MSVC)
    target_compile_options(pi-desktop PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:/utf-8 /W4 /EHsc>
    )
endif()

set(WEBVIEW2_STATIC_LIB "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/lib/x64/WebView2LoaderStatic.lib")
if(NOT EXISTS "${WEBVIEW2_STATIC_LIB}")
    message(FATAL_ERROR "Missing WebView2LoaderStatic.lib at: ${WEBVIEW2_STATIC_LIB}")
endif()

target_link_libraries(pi-desktop PRIVATE
    "${WEBVIEW2_STATIC_LIB}"
    dwmapi
    version
    ole32
    shell32
    user32
    gdi32
    uuid
)

add_custom_command(TARGET pi-desktop POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/web"
        "$<TARGET_FILE_DIR:pi-desktop>/web"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/resources"
        "$<TARGET_FILE_DIR:pi-desktop>/resources"
    COMMENT "Copying web and resources assets to output directory"
)

option(BUILD_TESTING "Build pi-desktop unit tests" ON)
if(BUILD_TESTING)
    enable_testing()
    add_executable(pi-desktop-tests
        tests/test_core.cpp
        src/util.cpp
        src/sessions_store.cpp
        src/file_tree.cpp
        src/git_util.cpp
        src/pi_session.cpp
    )
    target_include_directories(pi-desktop-tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    )
    target_compile_definitions(pi-desktop-tests PRIVATE
        UNICODE
        _UNICODE
        NOMINMAX
        PI_DESKTOP_VERSION_STR="${PI_DESKTOP_VERSION_STRING}"
    )
    if(MSVC)
        target_compile_options(pi-desktop-tests PRIVATE /utf-8 /W4 /EHsc)
    endif()
    target_link_libraries(pi-desktop-tests PRIVATE version ole32 shell32 user32)
    add_test(NAME pi_desktop_core_tests COMMAND pi-desktop-tests)

    find_program(NODE_EXECUTABLE node)
    if(NODE_EXECUTABLE)
        add_test(
            NAME pi_desktop_approval_ext_tests
            COMMAND "${NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_approval_ext.mjs"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        )
    endif()
endif()
