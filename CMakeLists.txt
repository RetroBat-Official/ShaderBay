cmake_minimum_required(VERSION 3.25)

include(cmake/ProductInfo.cmake)

project(${PRODUCT_NAME}
    VERSION ${PRODUCT_VERSION}
    LANGUAGES CXX RC
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static C++ runtime: no redistributable to install. The libraries of ShaderGlass need it too.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "${PRODUCT_NAME} only targets 64-bit Windows.")
endif()

include(cmake/Dependencies.cmake)
if(NOT EXISTS "${SHADERGLASS_SOURCE_DIR}/lib/glslang.lib")
    message(FATAL_ERROR
        "Dependency not found: ${SHADERGLASS_SOURCE_DIR}\n"
        "Run this first: cmake -P cmake/RestoreDependencies.cmake"
    )
endif()

set(GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(cmake/Product.h.in "${GENERATED_DIR}/Product.h" @ONLY)

# Gives a target the name of the product, and a version resource. An icon can follow the description.
function(set_product_output target extension file_type description)
    set(RC_ICON "")
    if(ARGC GREATER 4)
        set(RC_ICON "1 ICON \"${CMAKE_CURRENT_SOURCE_DIR}/${ARGV4}\"")
        set_property(SOURCE "${GENERATED_DIR}/${target}.rc" APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${ARGV4}")
    endif()
    set(RC_FILE_NAME "${PRODUCT_NAME}${extension}")
    set(RC_FILE_TYPE "${file_type}")
    set(RC_FILE_DESCRIPTION "${description}")
    configure_file(cmake/Version.rc.in "${GENERATED_DIR}/${target}.rc" @ONLY)
    target_sources(${target} PRIVATE "${GENERATED_DIR}/${target}.rc")
    set_target_properties(${target} PROPERTIES OUTPUT_NAME "${PRODUCT_NAME}")
endfunction()

# Files that come from ShaderGlass, see src/engine/README.md. Their own warnings are not ours.
add_library(shader_engine STATIC
    src/engine/compiler/GLSL.cpp
    src/engine/compiler/HLSL.cpp
    src/engine/compiler/SPIRV.cpp
    src/engine/compiler/ShaderCache.cpp
    src/engine/compiler/ShaderGC.cpp
    src/engine/compiler/sha256.cpp
    src/engine/renderer/Preset.cpp
    src/engine/renderer/Shader.cpp
    src/engine/renderer/ShaderGlass.cpp
    src/engine/renderer/ShaderPass.cpp
    src/engine/renderer/Texture.cpp
    src/engine/renderer/WIC/WICTextureLoader11.cpp
)
target_include_directories(shader_engine
    PRIVATE
        "${SHADERGLASS_SOURCE_DIR}/ShaderGC"
        "${SHADERGLASS_SOURCE_DIR}/ShaderGC/include"
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/compiler"
)
target_compile_definitions(shader_engine PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(shader_engine PUBLIC /utf-8 PRIVATE /MP)
target_link_directories(shader_engine PUBLIC "${SHADERGLASS_SOURCE_DIR}/lib")
target_link_libraries(shader_engine PUBLIC windowsapp d3d11 dxgi dxguid d3dcompiler dwmapi)

# The code of the DLL, without its exports, so that the tests can use it too.
add_library(shader_core STATIC
    src/capture/WindowCapture.cpp
    src/core/Com.cpp
    src/core/Log.cpp
    src/core/Result.cpp
    src/core/Settings.cpp
    src/layout/AutoLayout.cpp
    src/layout/Bezel.cpp
    src/layout/ImageMeasure.cpp
    src/output/OutputWindow.cpp
    src/output/PresetCompiler.cpp
    src/output/Session.cpp
)
target_include_directories(shader_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${GENERATED_DIR}"
)
# SHADER_EXPORTS is also set here: this code never imports the functions of the DLL.
target_compile_definitions(shader_core PRIVATE SHADER_EXPORTS)
target_compile_options(shader_core PRIVATE /W4 /MP)
target_link_libraries(shader_core PUBLIC shader_engine)

add_library(shader_layer SHARED src/api/Api.cpp)
target_include_directories(shader_layer INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(shader_layer PRIVATE SHADER_EXPORTS)
target_compile_options(shader_layer PRIVATE /W4)
target_link_libraries(shader_layer PRIVATE shader_core)
set_product_output(shader_layer ".dll" VFT_DLL "${PRODUCT_DLL_DESCRIPTION}")

# Example of the settings file, next to the DLL.
set(EXAMPLE_SETTINGS "${GENERATED_DIR}/${PRODUCT_NAME}.example.ini")
configure_file(cmake/Settings.ini.in "${EXAMPLE_SETTINGS}" @ONLY NEWLINE_STYLE CRLF)
add_custom_command(TARGET shader_layer POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${EXAMPLE_SETTINGS}" "$<TARGET_FILE_DIR:shader_layer>"
    VERBATIM)

add_executable(shader_cli src/cli/main.cpp)
target_include_directories(shader_cli PRIVATE "${GENERATED_DIR}")
target_compile_definitions(shader_cli PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(shader_cli PRIVATE /utf-8 /W4)
target_link_libraries(shader_cli PRIVATE shader_layer)
set_product_output(shader_cli ".exe" VFT_APP "${PRODUCT_EXE_DESCRIPTION}" resources/app.ico)
# The DLL has the same base name, so the debug files would overwrite each other.
set_target_properties(shader_cli PROPERTIES PDB_NAME "${PRODUCT_NAME}.cli")

# These tests only use the DLL. The session tests open a small window for a few seconds.
enable_testing()
add_executable(shader_tests tests/Tests.cpp)
target_compile_definitions(shader_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE
    TEST_DATA_DIR=L"${CMAKE_CURRENT_SOURCE_DIR}/tests/data/")
target_compile_options(shader_tests PRIVATE /utf-8 /W4)
target_link_libraries(shader_tests PRIVATE shader_layer)
add_test(NAME arguments COMMAND shader_tests arguments)
add_test(NAME session COMMAND shader_tests session)
add_test(NAME restart COMMAND shader_tests restart)
add_test(NAME automatic COMMAND shader_tests automatic)
set_tests_properties(session restart automatic PROPERTIES TIMEOUT 120)

# Tests of the measures, on pictures made in memory.
add_executable(layout_tests tests/LayoutTests.cpp)
target_compile_options(layout_tests PRIVATE /W4)
target_link_libraries(layout_tests PRIVATE shader_core)
add_test(NAME layout COMMAND layout_tests)

add_executable(settings_tests tests/SettingsTests.cpp)
target_compile_definitions(settings_tests PRIVATE EXAMPLE_FILE="${EXAMPLE_SETTINGS}")
target_compile_options(settings_tests PRIVATE /W4)
target_link_libraries(settings_tests PRIVATE shader_core)
add_test(NAME settings COMMAND settings_tests)
