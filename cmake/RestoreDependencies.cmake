# Downloads the pinned source of ShaderGlass (about 100 MB), checks its hash and extracts what is needed.
#
#   cmake -P cmake/RestoreDependencies.cmake
#
# To use another folder, pass -DDEPS_DIR=<absolute path> before -P, and again when configuring.
# Finished steps are skipped. Delete the folder to start again.

cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/Dependencies.cmake")

if(EXISTS "${SHADERGLASS_PACKAGE_DIR}")
    message(STATUS "Already present: ${SHADERGLASS_PACKAGE_DIR}")
    return()
endif()

set(archive "${SHADERGLASS_PACKAGE_DIR}.zip")
set(partial "${SHADERGLASS_PACKAGE_DIR}.partial")
message(STATUS "Downloading ${SHADERGLASS_URL}")
# Does nothing if the file is already there with the right hash.
file(DOWNLOAD "${SHADERGLASS_URL}" "${archive}"
    EXPECTED_HASH "SHA256=${SHADERGLASS_SHA256}"
    TLS_VERIFY ON
    INACTIVITY_TIMEOUT 60
)

# Work in a temporary folder and rename at the end: a folder with its final name is always complete.
# The shader library is left out: it is large, and its paths are too long for some tools.
file(REMOVE_RECURSE "${partial}")
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${partial}" PATTERNS
    "ShaderGlass-${SHADERGLASS_VERSION}/LICENSE"
    "ShaderGlass-${SHADERGLASS_VERSION}/lib/*"
    "ShaderGlass-${SHADERGLASS_VERSION}/ShaderGC/include/*"
)
file(RENAME "${partial}" "${SHADERGLASS_PACKAGE_DIR}")
file(REMOVE "${archive}")

message(STATUS "Dependencies ready in ${DEPS_DIR}")
