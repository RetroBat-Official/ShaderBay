# Pinned source of ShaderGlass. This is the only place that contains its version, address and hash.
# Included by CMakeLists.txt, which reads the files, and by RestoreDependencies.cmake, which creates them.
#
# Only its copies of glslang, SPIRV-Cross and nlohmann/json come from there: headers and x64
# static libraries. The files of ShaderGlass that this project adapts are in src/engine.

set(SHADERGLASS_VERSION "1.3.2")
set(SHADERGLASS_URL "https://github.com/mausimus/ShaderGlass/archive/refs/tags/v${SHADERGLASS_VERSION}.zip")
set(SHADERGLASS_SHA256 "e7d27ae6ac15ea115e17f3b4236e0f6c60ee944de86701a4b6e69990b6b0544e")

get_filename_component(default_deps_dir "${CMAKE_CURRENT_LIST_DIR}/../build/deps" ABSOLUTE)
set(DEPS_DIR "${default_deps_dir}" CACHE PATH "Folder of the restored packages")

# Versions are part of the folder names, so changing one never reuses old files.
set(SHADERGLASS_PACKAGE_DIR "${DEPS_DIR}/shaderglass-${SHADERGLASS_VERSION}")
set(SHADERGLASS_SOURCE_DIR "${SHADERGLASS_PACKAGE_DIR}/ShaderGlass-${SHADERGLASS_VERSION}")
