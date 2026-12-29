# Ozora Connect - native build.
#   Android: driven by Gradle.          Desktop (development): cmake -S app/src/main/cpp -B build && cmake --build build
cmake_minimum_required(VERSION 3.22.1)
project(ozoraconnect LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
include(FetchContent)

set(FRAMEWORK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../../framework")
set(VENDOR "${CMAKE_CURRENT_SOURCE_DIR}/vendor")

# Each dependency comes from vendor/<name> when present, otherwise it is downloaded from GitHub at the pinned tag.
function(oz_source name repo tag)
    if(EXISTS "${VENDOR}/${name}/CMakeLists.txt")
        set(${name}_DIR_OUT "${VENDOR}/${name}" PARENT_SCOPE)
    else()
        FetchContent_Declare(${name} GIT_REPOSITORY ${repo} GIT_TAG ${tag} GIT_SHALLOW TRUE ${ARGN} SOURCE_SUBDIR _none)
        FetchContent_MakeAvailable(${name})
        FetchContent_GetProperties(${name})
        string(TOLOWER ${name} lower)
        set(${name}_DIR_OUT "${${lower}_SOURCE_DIR}" PARENT_SCOPE)
    endif()
endfunction()

# SDL's version must match the Java glue in app/src/main/java/org/libsdl/app (3.4.14).
oz_source(SDL3 https://github.com/libsdl-org/SDL.git release-3.4.14)
oz_source(SDL_ttf https://github.com/libsdl-org/SDL_ttf.git release-3.2.2 GIT_SUBMODULES external/freetype)
oz_source(opus https://github.com/xiph/opus.git v1.5.2)

if(ANDROID)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDLTTF_VENDORED ON CACHE BOOL "" FORCE)
endif()
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
add_subdirectory(${SDL3_DIR_OUT} sdl3 EXCLUDE_FROM_ALL)
set(SDLTTF_HARFBUZZ OFF CACHE BOOL "" FORCE)
set(SDLTTF_PLUTOSVG OFF CACHE BOOL "" FORCE)
set(SDLTTF_SAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(${SDL_ttf_DIR_OUT} sdl3_ttf EXCLUDE_FROM_ALL)
add_subdirectory(${opus_DIR_OUT} opus EXCLUDE_FROM_ALL)

set(FW_WITH_MIXER OFF CACHE BOOL "" FORCE)
set(FW_WITH_IMAGE OFF CACHE BOOL "" FORCE)
add_subdirectory(${FRAMEWORK_DIR} ${CMAKE_CURRENT_BINARY_DIR}/fw)

set(SOURCES main.cpp ConnectApp.cpp net/Session.cpp image/Image.cpp
    ui/Painter.cpp ui/Look.cpp ui/Gui.cpp
    screens/Screen.cpp screens/RadarState.cpp screens/LinkScreen.cpp screens/SettingsState.cpp screens/DeviceScreen.cpp screens/ChatScreen.cpp)

if(ANDROID)
    add_library(main SHARED ${SOURCES} platform/Android.cpp audio/AAudioDevice.cpp)
    set(TARGET main)
    target_link_libraries(main PRIVATE log android aaudio)
    target_link_options(main PRIVATE "-Wl,-z,max-page-size=16384")
else()
    add_executable(ozoraconnect ${SOURCES} link/LanLink.cpp platform/PlatformDesktop.cpp audio/SdlAudioDevice.cpp)
    set(TARGET ozoraconnect)
    add_custom_command(TARGET ozoraconnect POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/../assets $<TARGET_FILE_DIR:ozoraconnect>/assets)

    enable_testing()
    add_executable(core_tests tests/core_tests.cpp net/Session.cpp image/Image.cpp)
    target_include_directories(core_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(core_tests PRIVATE opus pthread)
    add_test(NAME core COMMAND core_tests)
endif()
target_include_directories(${TARGET} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(${TARGET} PRIVATE SDL_DISABLE_HIDAPI)
target_link_libraries(${TARGET} PRIVATE fw SDL3::SDL3 SDL3_ttf::SDL3_ttf opus)
