cmake_minimum_required(VERSION 3.25)

# CMake's modern MSVC runtime selection must be enabled before project().
if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

# -----------------------------------------------------------------------------
# Zero-setup vcpkg discovery & optional automatic bootstrap (Windows/Linux).
# Priority:
#   1. Explicit -DCMAKE_TOOLCHAIN_FILE
#   2. Explicit -DPENUMBRA_VCPKG_ROOT
#   3. Environment variables: VCPKG_ROOT, VCPKG_INSTALLATION_ROOT (GitHub Actions)
#   4. Standard user install path (C:/vcpkg on Windows, $HOME/vcpkg on Linux)
#   5. Automatic local clone & bootstrap under ${CMAKE_BINARY_DIR}/vcpkg
# -----------------------------------------------------------------------------
option(PENUMBRA_AUTO_VCPKG
    "Automatically clone and bootstrap vcpkg into the build directory if no vcpkg installation is found" ON)

if(NOT CMAKE_TOOLCHAIN_FILE)
    set(_penumbra_vcpkg_candidates "")
    if(DEFINED PENUMBRA_VCPKG_ROOT AND NOT PENUMBRA_VCPKG_ROOT STREQUAL "")
        list(APPEND _penumbra_vcpkg_candidates "${PENUMBRA_VCPKG_ROOT}")
    endif()
    if(DEFINED ENV{VCPKG_ROOT} AND NOT "$ENV{VCPKG_ROOT}" STREQUAL "")
        list(APPEND _penumbra_vcpkg_candidates "$ENV{VCPKG_ROOT}")
    endif()
    if(DEFINED ENV{VCPKG_INSTALLATION_ROOT} AND NOT "$ENV{VCPKG_INSTALLATION_ROOT}" STREQUAL "")
        list(APPEND _penumbra_vcpkg_candidates "$ENV{VCPKG_INSTALLATION_ROOT}")
    endif()
    if(CMAKE_HOST_WIN32)
        list(APPEND _penumbra_vcpkg_candidates "C:/vcpkg")
    elseif(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
        list(APPEND _penumbra_vcpkg_candidates "$ENV{HOME}/vcpkg")
    endif()
    list(APPEND _penumbra_vcpkg_candidates "${CMAKE_BINARY_DIR}/vcpkg")

    set(_penumbra_found_vcpkg "")
    foreach(_candidate IN LISTS _penumbra_vcpkg_candidates)
        if(EXISTS "${_candidate}/scripts/buildsystems/vcpkg.cmake")
            set(_penumbra_found_vcpkg "${_candidate}")
            break()
        endif()
    endforeach()

    if(NOT _penumbra_found_vcpkg AND PENUMBRA_AUTO_VCPKG)
        find_package(Git QUIET)
        if(Git_FOUND)
            set(_penumbra_auto_vcpkg_dir "${CMAKE_BINARY_DIR}/vcpkg")
            message(STATUS "No existing vcpkg found; bootstrapping vcpkg in ${_penumbra_auto_vcpkg_dir}...")
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" clone --depth 1 https://github.com/microsoft/vcpkg.git "${_penumbra_auto_vcpkg_dir}"
                RESULT_VARIABLE _vcpkg_clone_res)
            if(_vcpkg_clone_res EQUAL 0)
                if(CMAKE_HOST_WIN32)
                    execute_process(
                        COMMAND cmd /c bootstrap-vcpkg.bat -disableMetrics
                        WORKING_DIRECTORY "${_penumbra_auto_vcpkg_dir}"
                        RESULT_VARIABLE _vcpkg_boot_res)
                else()
                    execute_process(
                        COMMAND sh bootstrap-vcpkg.sh -disableMetrics
                        WORKING_DIRECTORY "${_penumbra_auto_vcpkg_dir}"
                        RESULT_VARIABLE _vcpkg_boot_res)
                endif()
                if(_vcpkg_boot_res EQUAL 0 AND EXISTS "${_penumbra_auto_vcpkg_dir}/scripts/buildsystems/vcpkg.cmake")
                    set(_penumbra_found_vcpkg "${_penumbra_auto_vcpkg_dir}")
                endif()
            endif()
        endif()
    endif()

    if(_penumbra_found_vcpkg)
        set(PENUMBRA_VCPKG_ROOT "${_penumbra_found_vcpkg}" CACHE PATH
            "Root directory of the vcpkg checkout" FORCE)
        set(CMAKE_TOOLCHAIN_FILE "${_penumbra_found_vcpkg}/scripts/buildsystems/vcpkg.cmake" CACHE FILEPATH
            "vcpkg CMake toolchain file")
        set(VCPKG_MANIFEST_MODE ON CACHE BOOL
            "Use vcpkg.json to install this project's dependencies" FORCE)
        if(CMAKE_HOST_WIN32)
            set(VCPKG_APPLOCAL_DEPS ON CACHE BOOL
                "Copy vcpkg runtime DLL dependencies beside the game executable" FORCE)
        endif()
    endif()
endif()

if(CMAKE_HOST_WIN32 AND NOT DEFINED VCPKG_TARGET_TRIPLET)
    if(CMAKE_GENERATOR_PLATFORM MATCHES "^(Win32|x86)$")
        set(_penumbra_vcpkg_triplet "x86-windows")
    elseif(CMAKE_GENERATOR_PLATFORM MATCHES "^ARM64$")
        set(_penumbra_vcpkg_triplet "arm64-windows")
    else()
        set(_penumbra_vcpkg_triplet "x64-windows")
    endif()
    set(VCPKG_TARGET_TRIPLET "${_penumbra_vcpkg_triplet}" CACHE STRING
        "vcpkg triplet used by PenumbraOvertureNVRHI")
endif()

if(NOT DEFINED VCPKG_OVERLAY_TRIPLETS)
    set(VCPKG_OVERLAY_TRIPLETS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/vcpkg-triplets" CACHE PATH
        "Overlay vcpkg triplets for cross-platform compatibility")
endif()

option(PENUMBRA_WITH_VULKAN "Build the Vulkan render backend (NVRHI) next to the OpenGL one" ON)
if(PENUMBRA_WITH_VULKAN)
    # Dependencies of the backend, see vcpkg.json. Has to be set before project().
    list(APPEND VCPKG_MANIFEST_FEATURES "vulkan")
endif()

project(PenumbraOvertureNVRHI
    VERSION 0.1.0
    DESCRIPTION "Penumbra: Overture HPL1 SDL3 / GLSL port"
    LANGUAGES C CXX
)

if(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "Unsupported platform '${CMAKE_SYSTEM_NAME}': PenumbraOvertureNVRHI targets Windows and Linux only.")
endif()

add_compile_definitions(PENUMBRA_CMAKE_BUILD=1)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    # Match the dynamic CRT used by the x64-windows vcpkg triplet.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    add_compile_options(/MP /W3)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS _SCL_SECURE_NO_WARNINGS WIN32)
endif()

option(PENUMBRA_COPY_CORE_ASSETS "Copy the GLSL core/programs assets beside the executable" ON)
option(PENUMBRA_COPY_GAME_DATA "Stage the original Penumbra data files beside the executable" ON)

# The source repository deliberately does not include the commercial game's
# graphics/audio/level data. Users can point this at an existing Penumbra:
# Overture install or at a source-tree copy of the game's data files.
if(DEFINED ENV{PENUMBRA_GAME_DATA_DIR} AND NOT "$ENV{PENUMBRA_GAME_DATA_DIR}" STREQUAL "")
    set(_penumbra_game_data_default "$ENV{PENUMBRA_GAME_DATA_DIR}")
else()
    set(_penumbra_game_data_default "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
if(NOT DEFINED PENUMBRA_GAME_DATA_DIR OR PENUMBRA_GAME_DATA_DIR STREQUAL "")
    set(PENUMBRA_GAME_DATA_DIR "${_penumbra_game_data_default}" CACHE PATH
        "Directory containing the original Penumbra data (resources.cfg, config/, textures/, etc.)" FORCE)
else()
    set(PENUMBRA_GAME_DATA_DIR "${PENUMBRA_GAME_DATA_DIR}" CACHE PATH
        "Directory containing the original Penumbra data (resources.cfg, config/, textures/, etc.)")
endif()

option(PENUMBRA_USE_SOURCE_NEWTON_PENUMBRA "Build a native 64-bit source implementation of the Newton 1.53 API used by Penumbra" ON)

set(PENUMBRA_ENGINE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/Engine")
set(PENUMBRA_SOURCES_ROOT "${PENUMBRA_ENGINE_ROOT}/Sources")
set(PENUMBRA_HPL_ROOT "${PENUMBRA_SOURCES_ROOT}/HPL1/HPL")
set(PENUMBRA_OAL_ROOT "${PENUMBRA_SOURCES_ROOT}/OALWrapper/OALWrapper")
set(PENUMBRA_GAME_ROOT "${PENUMBRA_SOURCES_ROOT}/PenumbraOverture/PenumbraOverture")
set(PENUMBRA_NEWTON_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/NewtonPenumbra")

# Find the triplet directory both for classic vcpkg installs and manifest mode.
set(_penumbra_vcpkg_prefixes "")
if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
    list(APPEND _penumbra_vcpkg_prefixes
        "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
endif()
if(DEFINED VCPKG_TARGET_TRIPLET AND EXISTS "${CMAKE_BINARY_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}")
    list(APPEND _penumbra_vcpkg_prefixes
        "${CMAKE_BINARY_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}")
endif()
if(PENUMBRA_VCPKG_ROOT AND VCPKG_TARGET_TRIPLET)
    list(APPEND _penumbra_vcpkg_prefixes
        "${PENUMBRA_VCPKG_ROOT}/installed/${VCPKG_TARGET_TRIPLET}")
endif()
list(REMOVE_DUPLICATES _penumbra_vcpkg_prefixes)

set(_penumbra_include_hints "")
set(_penumbra_release_lib_hints "")
set(_penumbra_debug_lib_hints "")
foreach(_prefix IN LISTS _penumbra_vcpkg_prefixes)
    list(APPEND _penumbra_include_hints "${_prefix}/include")
    list(APPEND _penumbra_release_lib_hints "${_prefix}/lib")
    list(APPEND _penumbra_debug_lib_hints "${_prefix}/debug/lib")
endforeach()

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PenumbraFindLegacyLibrary.cmake")

# SDL libraries are discovered through their vcpkg CMake package exports.
find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)
find_package(SDL3_ttf CONFIG REQUIRED)
find_package(OpenGL REQUIRED)
# Prefer the vcpkg openal-soft CMake config over the FindOpenAL module.
find_package(OpenAL CONFIG QUIET)
if(NOT OpenAL_FOUND)
    find_package(OpenAL REQUIRED)
endif()
if(NOT WIN32)
    find_package(Threads REQUIRED)
endif()

function(penumbra_choose_target out_var label)
    foreach(_candidate IN LISTS ARGN)
        if(TARGET "${_candidate}")
            set(${out_var} "${_candidate}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    message(FATAL_ERROR
        "Could not determine the CMake target for ${label}. Found packages but none of these targets exists: ${ARGN}")
endfunction()

penumbra_choose_target(PENUMBRA_SDL_TARGET "SDL3"
    SDL3::SDL3 SDL3::SDL3-shared SDL3::SDL3-static)
penumbra_choose_target(PENUMBRA_SDL_IMAGE_TARGET "SDL3_image"
    SDL3_image::SDL3_image SDL3_image::SDL3_image-shared SDL3_image::SDL3_image-static)
penumbra_choose_target(PENUMBRA_SDL_TTF_TARGET "SDL3_ttf"
    SDL3_ttf::SDL3_ttf SDL3_ttf::SDL3_ttf-shared SDL3_ttf::SDL3_ttf-static)

if(NOT TARGET OpenAL::OpenAL)
    message(FATAL_ERROR "OpenAL was found, but the OpenAL::OpenAL target is missing. Install openal-soft using vcpkg.")
endif()
if(NOT TARGET OpenGL::GL)
    message(FATAL_ERROR "CMake could not create OpenGL::GL. Install your platform's OpenGL development package.")
endif()
set(PENUMBRA_GL_TARGET OpenGL::GL)
if(NOT TARGET OpenGL::GLU)
    message(FATAL_ERROR "OpenGL GLU was not found. The legacy HPL1 renderer requires GLU (e.g. libglu1-mesa-dev on Linux or Windows SDK on Windows).")
endif()
set(PENUMBRA_GLU_TARGET OpenGL::GLU)

# Dependencies that predate exported modern CMake targets are resolved from vcpkg or system paths.
penumbra_import_legacy_library(Penumbra::Ogg
    PREFIX PENUMBRA_OGG
    HEADER "ogg/ogg.h"
    NAMES ogg libogg)
penumbra_import_legacy_library(Penumbra::Vorbis
    PREFIX PENUMBRA_VORBIS
    HEADER "vorbis/codec.h"
    NAMES vorbis libvorbis)
penumbra_import_legacy_library(Penumbra::VorbisFile
    PREFIX PENUMBRA_VORBISFILE
    HEADER "vorbis/vorbisfile.h"
    NAMES vorbisfile libvorbisfile)
penumbra_import_legacy_library(Penumbra::Theora
    PREFIX PENUMBRA_THEORA
    HEADER "theora/theora.h"
    NAMES theoradec theora libtheora)

# AngelScript is resolved from vcpkg (or modern system package).
unset(PENUMBRA_ANGELSCRIPT_INCLUDE_DIR CACHE)
unset(PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE CACHE)
unset(PENUMBRA_ANGELSCRIPT_LIBRARY_DEBUG CACHE)
find_path(PENUMBRA_ANGELSCRIPT_INCLUDE_DIR
    NAMES angelscript.h
    HINTS ${_penumbra_vcpkg_prefixes}
    PATH_SUFFIXES include)
find_library(PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE
    NAMES angelscript AngelScript
    HINTS ${_penumbra_vcpkg_prefixes}
    PATH_SUFFIXES lib)
find_library(PENUMBRA_ANGELSCRIPT_LIBRARY_DEBUG
    NAMES angelscript AngelScript
    HINTS ${_penumbra_vcpkg_prefixes}
    PATH_SUFFIXES debug/lib lib)
if(NOT PENUMBRA_ANGELSCRIPT_INCLUDE_DIR OR NOT PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE)
    message(FATAL_ERROR
        "AngelScript was not found in the active vcpkg triplet or system paths. Install the 'angelscript' vcpkg dependency.")
endif()
if(NOT PENUMBRA_ANGELSCRIPT_LIBRARY_DEBUG)
    set(PENUMBRA_ANGELSCRIPT_LIBRARY_DEBUG "${PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE}")
endif()
if(NOT TARGET Penumbra::AngelScript)
    add_library(Penumbra::AngelScript UNKNOWN IMPORTED GLOBAL)
endif()
set_target_properties(Penumbra::AngelScript PROPERTIES
    IMPORTED_CONFIGURATIONS "DEBUG;RELEASE;RELWITHDEBINFO;MINSIZEREL"
    IMPORTED_LOCATION_DEBUG "${PENUMBRA_ANGELSCRIPT_LIBRARY_DEBUG}"
    IMPORTED_LOCATION_RELEASE "${PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE}"
    IMPORTED_LOCATION_RELWITHDEBINFO "${PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE}"
    IMPORTED_LOCATION_MINSIZEREL "${PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE}"
    INTERFACE_INCLUDE_DIRECTORIES "${PENUMBRA_ANGELSCRIPT_INCLUDE_DIR}")

if(PENUMBRA_USE_SOURCE_NEWTON_PENUMBRA)
    # Build the Penumbra-used Newton 1.53 API from source for native 64-bit builds.
    set(PENUMBRA_NEWTON_INCLUDE_DIR "${PENUMBRA_NEWTON_ROOT}" CACHE PATH
        "Newton 1.53 API headers used by the NewtonPenumbra source implementation" FORCE)
    add_library(NewtonPenumbra STATIC
        "${PENUMBRA_NEWTON_ROOT}/newton_penumbra.cpp")
    add_library(Penumbra::Newton ALIAS NewtonPenumbra)
    target_include_directories(NewtonPenumbra PUBLIC "${PENUMBRA_NEWTON_ROOT}")
    target_compile_features(NewtonPenumbra PUBLIC cxx_std_14)
    target_compile_definitions(NewtonPenumbra PUBLIC _NEWTON_USE_LIB=1)
    set_target_properties(NewtonPenumbra PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(MSVC)
        target_compile_options(NewtonPenumbra PRIVATE /W4 /permissive-)
    else()
        target_compile_options(NewtonPenumbra PRIVATE -Wall -Wextra -Wpedantic)
    endif()
else()
    penumbra_import_legacy_library(Penumbra::Newton
        PREFIX PENUMBRA_NEWTON
        HEADER "Newton.h"
        NAMES Newton newton)
endif()

# Resolve OpenAL headers from vcpkg/system paths.
find_path(PENUMBRA_OPENAL_INCLUDE_DIR
    NAMES AL/al.h OpenAL/al.h
    HINTS ${_penumbra_include_hints})

# Resolve source files from their owning directories.
file(GLOB_RECURSE PENUMBRA_HPL_SOURCES CONFIGURE_DEPENDS
    "${PENUMBRA_HPL_ROOT}/*.cpp" "${PENUMBRA_HPL_ROOT}/*.c")
if(WIN32)
    list(FILTER PENUMBRA_HPL_SOURCES EXCLUDE REGEX "Platform/posix\\.cpp$")
else()
    list(FILTER PENUMBRA_HPL_SOURCES EXCLUDE REGEX "Platform/win32\\.cpp$")
endif()

# The Vulkan backend is a target of its own.
set(PENUMBRA_VULKAN_SOURCES ${PENUMBRA_HPL_SOURCES})
list(FILTER PENUMBRA_VULKAN_SOURCES INCLUDE REGEX "Implementation/NVRHI/")
list(FILTER PENUMBRA_HPL_SOURCES EXCLUDE REGEX "Implementation/NVRHI/")

file(GLOB_RECURSE PENUMBRA_OAL_SOURCES CONFIGURE_DEPENDS
    "${PENUMBRA_OAL_ROOT}/*.cpp" "${PENUMBRA_OAL_ROOT}/*.c")
file(GLOB_RECURSE PENUMBRA_GAME_SOURCES CONFIGURE_DEPENDS
    "${PENUMBRA_GAME_ROOT}/*.cpp" "${PENUMBRA_GAME_ROOT}/*.c")

if(NOT PENUMBRA_HPL_SOURCES)
    message(FATAL_ERROR "No HPL1 sources were found under ${PENUMBRA_HPL_ROOT}")
endif()
if(NOT PENUMBRA_OAL_SOURCES)
    message(FATAL_ERROR "No OALWrapper sources were found under ${PENUMBRA_OAL_ROOT}")
endif()
if(NOT PENUMBRA_GAME_SOURCES)
    message(FATAL_ERROR "No Penumbra: Overture sources were found under ${PENUMBRA_GAME_ROOT}")
endif()

# The arrays of the level scripts are an add-on of AngelScript.
set(PENUMBRA_SCRIPT_ARRAY_SOURCE "${PENUMBRA_ANGELSCRIPT_INCLUDE_DIR}/angelscript/scriptarray/scriptarray.cpp")
if(NOT EXISTS "${PENUMBRA_SCRIPT_ARRAY_SOURCE}")
    message(FATAL_ERROR "The add-ons of AngelScript were not found. Install the vcpkg dependency 'angelscript[addons]'.")
endif()

add_library(OALWrapper STATIC ${PENUMBRA_OAL_SOURCES})
add_library(HPL1 STATIC ${PENUMBRA_HPL_SOURCES} "${PENUMBRA_SCRIPT_ARRAY_SOURCE}")

foreach(_target IN ITEMS OALWrapper HPL1)
    target_compile_features(${_target} PUBLIC cxx_std_14)
    target_compile_definitions(${_target} PRIVATE
        _CRT_SECURE_NO_WARNINGS _SCL_SECURE_NO_WARNINGS)
    if(WIN32)
        target_compile_definitions(${_target} PRIVATE WIN32)
    endif()
endforeach()

target_include_directories(OALWrapper
    BEFORE PRIVATE
        "${PENUMBRA_OPENAL_INCLUDE_DIR}"
        "${PENUMBRA_OGG_INCLUDE_DIR}"
        "${PENUMBRA_VORBIS_INCLUDE_DIR}"
        "${PENUMBRA_VORBISFILE_INCLUDE_DIR}")
target_include_directories(OALWrapper
    PUBLIC
        "${PENUMBRA_OAL_ROOT}")
target_link_libraries(OALWrapper
    PUBLIC
        ${PENUMBRA_SDL_TARGET}
        OpenAL::OpenAL
        Penumbra::VorbisFile
        Penumbra::Vorbis
        Penumbra::Ogg)

target_include_directories(HPL1
    BEFORE PRIVATE
        "${PENUMBRA_OPENAL_INCLUDE_DIR}"
        "${PENUMBRA_OGG_INCLUDE_DIR}"
        "${PENUMBRA_VORBIS_INCLUDE_DIR}"
        "${PENUMBRA_VORBISFILE_INCLUDE_DIR}"
        "${PENUMBRA_THEORA_INCLUDE_DIR}"
        "${PENUMBRA_ANGELSCRIPT_INCLUDE_DIR}"
        "${PENUMBRA_NEWTON_INCLUDE_DIR}")
target_include_directories(HPL1
    PUBLIC
        "${PENUMBRA_HPL_ROOT}"
        "${PENUMBRA_SOURCES_ROOT}/HPL1"
        "${PENUMBRA_OAL_ROOT}")
target_link_libraries(HPL1
    PUBLIC
        ${PENUMBRA_SDL_TARGET}
        ${PENUMBRA_SDL_IMAGE_TARGET}
        ${PENUMBRA_SDL_TTF_TARGET}
        ${PENUMBRA_GL_TARGET}
        ${PENUMBRA_GLU_TARGET}
        OpenAL::OpenAL
        OALWrapper
        Penumbra::AngelScript
        Penumbra::Newton
        Penumbra::Theora
        Penumbra::Ogg
        Penumbra::Vorbis
        Penumbra::VorbisFile)

if(PENUMBRA_WITH_VULKAN)
    find_package(VulkanHeaders CONFIG REQUIRED)
    find_package(nvrhi CONFIG REQUIRED)
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PenumbraVulkanShaders.cmake")
    penumbra_add_vulkan_shaders(_penumbra_vulkan_shaders)

    # NVRHI needs C++17. Only this part is compiled with it, the rest of the
    # engine stays on C++14.
    add_library(HPL1Vulkan OBJECT ${PENUMBRA_VULKAN_SOURCES} ${_penumbra_vulkan_shaders})
    set_target_properties(HPL1Vulkan PROPERTIES CXX_STANDARD 17)
    target_compile_features(HPL1Vulkan PRIVATE cxx_std_17)
    target_compile_definitions(HPL1Vulkan PRIVATE
        _CRT_SECURE_NO_WARNINGS _SCL_SECURE_NO_WARNINGS NOMINMAX)
    if(WIN32)
        target_compile_definitions(HPL1Vulkan PRIVATE WIN32)
    endif()
    target_include_directories(HPL1Vulkan PRIVATE
        "${PENUMBRA_HPL_ROOT}"
        "${PENUMBRA_SOURCES_ROOT}/HPL1"
        "${CMAKE_BINARY_DIR}/vulkan-shaders")
    # The order matters for static libraries, nvrhi_vk uses nvrhi.
    target_link_libraries(HPL1Vulkan PRIVATE
        nvrhi_vk nvrhi Vulkan::Headers ${PENUMBRA_SDL_TARGET} ${PENUMBRA_SDL_TTF_TARGET})

    target_sources(HPL1 PRIVATE $<TARGET_OBJECTS:HPL1Vulkan>)
    target_compile_definitions(HPL1 PUBLIC PENUMBRA_WITH_VULKAN=1)
    target_link_libraries(HPL1 PUBLIC nvrhi_vk nvrhi ${CMAKE_DL_LIBS})
endif()

option(PENUMBRA_BUILD_RENDER_TEST
    "Build PenumbraRenderTest, which compares the pictures of the render backends" OFF)
if(PENUMBRA_BUILD_RENDER_TEST)
    add_executable(PenumbraRenderTest
        tools/render-test/RenderTest.cpp
        tools/render-test/WorldTest.cpp)
    target_include_directories(PenumbraRenderTest PRIVATE
        "${PENUMBRA_HPL_ROOT}" "${PENUMBRA_SOURCES_ROOT}/HPL1")
    target_link_libraries(PenumbraRenderTest PRIVATE HPL1 OALWrapper)
    if(WIN32)
        target_compile_definitions(PenumbraRenderTest PRIVATE WIN32 _CRT_SECURE_NO_WARNINGS)
        target_link_libraries(PenumbraRenderTest PRIVATE winmm user32 gdi32 shell32 advapi32)
        if(MSVC)
            # A console program, but the engine has the entry point WinMain.
            target_link_options(PenumbraRenderTest PRIVATE /ENTRY:WinMainCRTStartup)
        endif()
    else()
        target_link_libraries(PenumbraRenderTest PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
    endif()
endif()

if(WIN32)
    set(_penumbra_win32_resources "")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/PenumbraOverture.rc")
        list(APPEND _penumbra_win32_resources
            "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/PenumbraOverture.rc")
    endif()
    add_executable(PenumbraOverture WIN32 ${PENUMBRA_GAME_SOURCES} ${_penumbra_win32_resources})
else()
    add_executable(PenumbraOverture ${PENUMBRA_GAME_SOURCES})
endif()
target_compile_features(PenumbraOverture PRIVATE cxx_std_14)
target_compile_definitions(PenumbraOverture PRIVATE
    _CRT_SECURE_NO_WARNINGS _SCL_SECURE_NO_WARNINGS)
if(WIN32)
    target_compile_definitions(PenumbraOverture PRIVATE WIN32)
endif()
target_include_directories(PenumbraOverture
    BEFORE PRIVATE
        "${PENUMBRA_OPENAL_INCLUDE_DIR}"
        "${PENUMBRA_OGG_INCLUDE_DIR}"
        "${PENUMBRA_VORBIS_INCLUDE_DIR}"
        "${PENUMBRA_VORBISFILE_INCLUDE_DIR}"
        "${PENUMBRA_THEORA_INCLUDE_DIR}"
        "${PENUMBRA_ANGELSCRIPT_INCLUDE_DIR}"
        "${PENUMBRA_NEWTON_INCLUDE_DIR}")
target_include_directories(PenumbraOverture
    PRIVATE
        "${PENUMBRA_GAME_ROOT}"
        "${PENUMBRA_HPL_ROOT}"
        "${PENUMBRA_SOURCES_ROOT}/HPL1"
        "${PENUMBRA_OAL_ROOT}")
target_link_libraries(PenumbraOverture
    PRIVATE
        HPL1
        OALWrapper
        ${PENUMBRA_SDL_TARGET}
        ${PENUMBRA_SDL_IMAGE_TARGET}
        ${PENUMBRA_SDL_TTF_TARGET}
        ${PENUMBRA_GL_TARGET}
        ${PENUMBRA_GLU_TARGET}
        OpenAL::OpenAL
        Penumbra::AngelScript
        Penumbra::Newton
        Penumbra::Theora
        Penumbra::VorbisFile
        Penumbra::Vorbis
        Penumbra::Ogg)

if(WIN32)
    target_link_libraries(PenumbraOverture PRIVATE
        wsock32 ws2_32 comctl32 winmm user32 gdi32 shell32 advapi32)
else()
    target_link_libraries(PenumbraOverture PRIVATE
        Threads::Threads ${CMAKE_DL_LIBS})
endif()

option(PENUMBRA_BUILD_LAUNCHER "Build PenumbraLauncher, a window for all settings" ON)
if(PENUMBRA_BUILD_LAUNCHER)
    # Not from vcpkg: its port turns on all features of SDL3, which need many
    # more packages on Linux.
    include(FetchContent)
    FetchContent_Declare(imgui
        URL https://github.com/ocornut/imgui/archive/v1.93.1.tar.gz
        URL_HASH SHA512=50019f2d4681795dd290ef9ee009488e96022ea2e27409d24d5308bda03d2304b9547837fdd7baa806b23edc0f88f350a411d18fcc59d3954693cf6040d8a53f)
    FetchContent_MakeAvailable(imgui)
    add_library(PenumbraImGui STATIC
        "${imgui_SOURCE_DIR}/imgui.cpp"
        "${imgui_SOURCE_DIR}/imgui_draw.cpp"
        "${imgui_SOURCE_DIR}/imgui_tables.cpp"
        "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
        "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
        "${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp"
        "${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp")
    target_include_directories(PenumbraImGui PUBLIC
        "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends" "${imgui_SOURCE_DIR}/misc/cpp")
    target_link_libraries(PenumbraImGui PUBLIC ${PENUMBRA_SDL_TARGET})
    file(GLOB _penumbra_tinyxml_sources "${PENUMBRA_HPL_ROOT}/Implementation/TinyXML/*.cpp")
    add_executable(PenumbraLauncher WIN32 launcher/Launcher.cpp
        ${_penumbra_tinyxml_sources} $<$<BOOL:${WIN32}>:${CMAKE_CURRENT_SOURCE_DIR}/launcher/Launcher.rc>)
    target_include_directories(PenumbraLauncher PRIVATE
        "${PENUMBRA_HPL_ROOT}" "${PENUMBRA_GAME_ROOT}" "${PENUMBRA_OPENAL_INCLUDE_DIR}")
    target_link_libraries(PenumbraLauncher PRIVATE PenumbraImGui
        ${PENUMBRA_SDL_TARGET} ${PENUMBRA_SDL_IMAGE_TARGET} OpenAL::OpenAL)
    if(WIN32)
        # The first setup, which copies the original game.
        target_sources(PenumbraLauncher PRIVATE launcher/Setup.cpp launcher/Setup.h)
        set_target_properties(PenumbraLauncher PROPERTIES CXX_STANDARD 17)
        target_link_libraries(PenumbraLauncher PRIVATE shell32 ole32 uuid advapi32 user32)
    endif()
    # Next to the game, which it starts.
    set_target_properties(PenumbraLauncher PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
    install(TARGETS PenumbraLauncher RUNTIME DESTINATION .)
endif()

# Match the legacy project layout while keeping all generated files in the
# CMake build directory.
set_target_properties(PenumbraOverture PROPERTIES
    OUTPUT_NAME "PenumbraOverture"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:PenumbraOverture>")
foreach(_config IN ITEMS Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${_config}" _config_upper)
    set_target_properties(PenumbraOverture PROPERTIES
        "RUNTIME_OUTPUT_DIRECTORY_${_config_upper}" "${CMAKE_BINARY_DIR}/bin/${_config}")
endforeach()

set(PENUMBRA_RESOURCES_OUTPUT_DIR "$<TARGET_FILE_DIR:PenumbraOverture>")

if(PENUMBRA_COPY_CORE_ASSETS)
    add_custom_command(TARGET PenumbraOverture POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/core"
            "${PENUMBRA_RESOURCES_OUTPUT_DIR}/core"
        COMMENT "Copying core shader and texture assets for PenumbraOverture")
endif()

# Stage documentation and license files (README / COPYING) alongside the
# executable.
set(_penumbra_doc_files "")
foreach(_doc_name IN ITEMS README.md README COPYING COPYING.txt LICENSE LICENSE.md LICENSE.txt)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_doc_name}")
        list(APPEND _penumbra_doc_files "${CMAKE_CURRENT_SOURCE_DIR}/${_doc_name}")
        add_custom_command(TARGET PenumbraOverture POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/${_doc_name}"
                "${PENUMBRA_RESOURCES_OUTPUT_DIR}/${_doc_name}"
            COMMENT "Copying ${_doc_name} for PenumbraOverture")
    endif()
endforeach()

# The libraries that are shipped with the game ask for their license texts.
set(_penumbra_licenses "${CMAKE_BINARY_DIR}/THIRD-PARTY-LICENSES.txt")
file(GLOB _license_files "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/*/copyright")
list(FILTER _license_files EXCLUDE REGEX "/share/vcpkg-")
if(TARGET PenumbraImGui)
    list(APPEND _license_files "${imgui_SOURCE_DIR}/LICENSE.txt")
endif()
file(WRITE "${_penumbra_licenses}" "Licenses of the libraries that Penumbra: Overture NVRHI uses\n")
foreach(_license_file IN LISTS _license_files)
    cmake_path(GET _license_file PARENT_PATH _library)
    cmake_path(GET _library FILENAME _library)
    file(READ "${_license_file}" _license_text)
    file(APPEND "${_penumbra_licenses}" "\n==================== ${_library} ====================\n\n${_license_text}\n")
endforeach()
list(APPEND _penumbra_doc_files "${_penumbra_licenses}")
add_custom_command(TARGET PenumbraOverture POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${_penumbra_licenses}" "${PENUMBRA_RESOURCES_OUTPUT_DIR}/THIRD-PARTY-LICENSES.txt"
    COMMENT "Copying THIRD-PARTY-LICENSES.txt for PenumbraOverture")

# Players may not have the runtime of Visual C++, then not even the launcher starts.
if(MSVC)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
    include(InstallRequiredSystemLibraries)
    if(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
        add_custom_command(TARGET PenumbraOverture POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} "${PENUMBRA_RESOURCES_OUTPUT_DIR}"
            COMMENT "Copying the Visual C++ runtime for PenumbraOverture")
    endif()
endif()

# The files of NVIDIA have a license of their own, so they are never in this repository.
option(PENUMBRA_BUNDLE_DLSS "Download the DLSS files of NVIDIA and put them next to the game" OFF)
if(PENUMBRA_BUNDLE_DLSS AND WIN32)
    set(_dlss_url "https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16")
    set(_dlss_dir "${CMAKE_BINARY_DIR}/dlss")
    file(DOWNLOAD "${_dlss_url}/lib/Windows_x86_64/rel/nvngx_dlss.dll" "${_dlss_dir}/nvngx_dlss.dll"
        EXPECTED_HASH SHA256=d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e)
    file(DOWNLOAD "${_dlss_url}/lib/Windows_x86_64/rel/nvngx_dlssd.dll" "${_dlss_dir}/nvngx_dlssd.dll"
        EXPECTED_HASH SHA256=b49435ae346f227feafe7bbe937d88277ea0ee7323975ec06488f377fdb46cee)
    file(DOWNLOAD "${_dlss_url}/LICENSE.txt" "${_dlss_dir}/NVIDIA-DLSS-LICENSE.txt"
        EXPECTED_HASH SHA256=d4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0)
    add_custom_command(TARGET PenumbraOverture POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${_dlss_dir}/nvngx_dlss.dll" "${_dlss_dir}/nvngx_dlssd.dll" "${_dlss_dir}/NVIDIA-DLSS-LICENSE.txt"
            "${PENUMBRA_RESOURCES_OUTPUT_DIR}"
        COMMENT "Copying the DLSS files for PenumbraOverture")
endif()

# The files of AMD have a license of their own too.
option(PENUMBRA_BUNDLE_FSR "Download the FSR files of AMD and put them next to the game" OFF)
if(PENUMBRA_BUNDLE_FSR AND WIN32)
    set(_fsr_url "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/Kits/FidelityFX")
    set(_fsr_dir "${CMAKE_BINARY_DIR}/fsr")
    file(DOWNLOAD "${_fsr_url}/signedbin/amd_fidelityfx_loader_vk.dll" "${_fsr_dir}/amd_fidelityfx_loader_vk.dll"
        EXPECTED_HASH SHA256=38a56a01fb3565c0757d9f5c1e4e69de4b65e5f2e5769b323b200dc1f142bab9)
    file(DOWNLOAD "${_fsr_url}/signedbin/amd_fidelityfx_upscaler_vk.dll" "${_fsr_dir}/amd_fidelityfx_upscaler_vk.dll"
        EXPECTED_HASH SHA256=4a7e895af6e0b615d40a84d59eb8c2b1054ad91cdd0c739567940270d51bdab7)
    file(DOWNLOAD "${_fsr_url}/docs/license.md" "${_fsr_dir}/AMD-FSR-LICENSE.txt"
        EXPECTED_HASH SHA256=32357259b965d6a8001e9e508ba60eda6034027c5923a7d226ffbaff813c2bfb)
    add_custom_command(TARGET PenumbraOverture POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${_fsr_dir}/amd_fidelityfx_loader_vk.dll" "${_fsr_dir}/amd_fidelityfx_upscaler_vk.dll" "${_fsr_dir}/AMD-FSR-LICENSE.txt"
            "${PENUMBRA_RESOURCES_OUTPUT_DIR}"
        COMMENT "Copying the FSR files for PenumbraOverture")
endif()

# Stage the game's runtime data when present.
if(PENUMBRA_COPY_GAME_DATA)
    set(_penumbra_game_data_root "${PENUMBRA_GAME_DATA_DIR}")
    if(IS_DIRECTORY "${_penumbra_game_data_root}")
        foreach(_root_file IN ITEMS resources.cfg materials.cfg)
            if(EXISTS "${_penumbra_game_data_root}/${_root_file}")
                add_custom_command(TARGET PenumbraOverture POST_BUILD
                    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                        "${_penumbra_game_data_root}/${_root_file}"
                        "${PENUMBRA_RESOURCES_OUTPUT_DIR}/${_root_file}"
                    COMMENT "Staging Penumbra ${_root_file}")
            endif()
        endforeach()
        if(IS_DIRECTORY "${_penumbra_game_data_root}/config")
            add_custom_command(TARGET PenumbraOverture POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_directory
                    "${_penumbra_game_data_root}/config"
                    "${PENUMBRA_RESOURCES_OUTPUT_DIR}/config"
                COMMENT "Staging Penumbra config/ files")
        endif()

        if(EXISTS "${_penumbra_game_data_root}/resources.cfg")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                "${_penumbra_game_data_root}/resources.cfg")
            file(READ "${_penumbra_game_data_root}/resources.cfg" _penumbra_resources_cfg)
            string(REGEX MATCHALL
                "[Pp][Aa][Tt][Hh][ \t\r\n]*=[ \t\r\n]*\"[^\"]+\""
                _penumbra_resource_path_attributes "${_penumbra_resources_cfg}")
            set(_penumbra_resource_dirs "")
            foreach(_attribute IN LISTS _penumbra_resource_path_attributes)
                string(REGEX REPLACE "^[^=]*=[ \t\r\n]*\"" "" _relative_dir "${_attribute}")
                string(REGEX REPLACE "\"$" "" _relative_dir "${_relative_dir}")
                string(REPLACE "\\" "/" _relative_dir "${_relative_dir}")
                string(REGEX REPLACE "^/+" "" _relative_dir "${_relative_dir}")
                string(REGEX REPLACE "/+$" "" _relative_dir "${_relative_dir}")
                cmake_path(NORMAL_PATH _relative_dir)
                if(_relative_dir STREQUAL "" OR _relative_dir STREQUAL ".")
                    continue()
                endif()
                if(IS_ABSOLUTE "${_relative_dir}" OR _relative_dir STREQUAL ".."
                   OR _relative_dir MATCHES "^\\.\\./")
                    message(WARNING
                        "Skipping unsafe/absolute resource path from resources.cfg: '${_relative_dir}'")
                    continue()
                endif()
                list(APPEND _penumbra_resource_dirs "${_relative_dir}")
            endforeach()
            list(REMOVE_DUPLICATES _penumbra_resource_dirs)

            foreach(_relative_dir IN LISTS _penumbra_resource_dirs)
                set(_resource_source "${_penumbra_game_data_root}/${_relative_dir}")
                if(IS_DIRECTORY "${_resource_source}")
                    add_custom_command(TARGET PenumbraOverture POST_BUILD
                        COMMAND "${CMAKE_COMMAND}" -E copy_directory
                            "${_resource_source}"
                            "${PENUMBRA_RESOURCES_OUTPUT_DIR}/${_relative_dir}"
                        COMMENT "Staging Penumbra resource directory ${_relative_dir}")
                endif()
            endforeach()
            message(STATUS "Penumbra game data root: ${_penumbra_game_data_root}")
        else()
            message(STATUS
                "No resources.cfg found in '${_penumbra_game_data_root}'. "
                "The executable will build cleanly; set PENUMBRA_GAME_DATA_DIR to stage commercial game data.")
        endif()
    endif()
endif()

install(TARGETS PenumbraOverture
    RUNTIME DESTINATION .)
if(_penumbra_doc_files)
    install(FILES ${_penumbra_doc_files} DESTINATION .)
endif()

# Ensure the runtime beside the executable is the same OpenAL Soft DLL that
# CMake found through vcpkg on Windows.
if(WIN32)
    set(PENUMBRA_OPENAL_RUNTIME_DLL "")
    foreach(_prefix IN LISTS _penumbra_vcpkg_prefixes)
        if(EXISTS "${_prefix}/bin/OpenAL32.dll")
            set(PENUMBRA_OPENAL_RUNTIME_DLL "${_prefix}/bin/OpenAL32.dll")
            break()
        endif()
    endforeach()
    if(PENUMBRA_OPENAL_RUNTIME_DLL)
        add_custom_command(TARGET PenumbraOverture POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${PENUMBRA_OPENAL_RUNTIME_DLL}"
                "$<TARGET_FILE_DIR:PenumbraOverture>/OpenAL32.dll"
            COMMENT "Copying vcpkg OpenAL Soft runtime beside PenumbraOverture")
    endif()
endif()

# Helpful IDE folder organization.
source_group(TREE "${PENUMBRA_HPL_ROOT}" PREFIX "HPL1" FILES ${PENUMBRA_HPL_SOURCES})
source_group(TREE "${PENUMBRA_OAL_ROOT}" PREFIX "OALWrapper" FILES ${PENUMBRA_OAL_SOURCES})
source_group(TREE "${PENUMBRA_GAME_ROOT}" PREFIX "PenumbraOverture" FILES ${PENUMBRA_GAME_SOURCES})

list(LENGTH PENUMBRA_HPL_SOURCES _penumbra_hpl_source_count)
list(LENGTH PENUMBRA_VULKAN_SOURCES _penumbra_vulkan_source_count)
list(LENGTH PENUMBRA_OAL_SOURCES _penumbra_oal_source_count)
list(LENGTH PENUMBRA_GAME_SOURCES _penumbra_game_source_count)
message(STATUS "Penumbra vcpkg root: ${PENUMBRA_VCPKG_ROOT}")
message(STATUS "Penumbra vcpkg triplet: ${VCPKG_TARGET_TRIPLET}")
message(STATUS "HPL1 source files: ${_penumbra_hpl_source_count}")
if(PENUMBRA_WITH_VULKAN)
    message(STATUS "Vulkan backend source files: ${_penumbra_vulkan_source_count}")
else()
    message(STATUS "Vulkan backend: off")
endif()
message(STATUS "OALWrapper source files: ${_penumbra_oal_source_count}")
message(STATUS "Game source files: ${_penumbra_game_source_count}")
