# Identity of the product. This is the only place that defines its name, version, author,
# copyright and descriptions. CMakeLists.txt, Version.rc.in and Product.h.in use them.

# Also the name of the DLL and of the executable.
set(PRODUCT_NAME "ShaderBay")
set(PRODUCT_VERSION "0.1.0")
set(PRODUCT_AUTHOR "${PRODUCT_NAME} contributors")
set(PRODUCT_COPYRIGHT "Copyright (C) 2026 ${PRODUCT_AUTHOR}. Contains ShaderGlass, Copyright (C) 2021-2025 mausimus. GPLv3.")
set(PRODUCT_DLL_DESCRIPTION "${PRODUCT_NAME} shader library")
set(PRODUCT_EXE_DESCRIPTION "${PRODUCT_NAME} command-line tool")
