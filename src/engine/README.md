# Files that come from ShaderGlass

Source: https://github.com/mausimus/ShaderGlass, version 1.3.2, GNU General Public License v3.0,
Copyright (C) 2021-2025 mausimus. Each modified file says so in its header, except the small
changes listed here.

| Folder | Origin | Changes |
|---|---|---|
| `compiler/` | `ShaderGC/` | A missing texture is an error. `framework.h` no longer defines `WIN32_LEAN_AND_MEAN`. `ShaderCache.*` keeps the compiled shaders in files. |
| `renderer/ShaderGlass.*` | `ShaderGlass/` | Mostly rewritten: draws one preset from a captured window into a given texture. |
| `renderer/Shader.cpp`, `ShaderPass.cpp`, `Texture.cpp` | `ShaderGlass/` | Failures are exceptions instead of asserts. |
| `renderer/pch.h`, `Errors.h` | new | |
| other files in `renderer/` | `ShaderGlass/` | None |

Some of these files have other authors:

- `renderer/WIC/`: DirectXTex and DirectXTK, Copyright (c) Microsoft Corporation, MIT License, see
  `renderer/WIC/LICENSE`.
- `renderer/Util/`: Copyright (c) 2019 Robert Mikhayelyan, MIT License, see `renderer/Util/LICENSE`.
- `compiler/sha256.*`: Brad Conte.

ShaderGlass also provides the libraries that `cmake/RestoreDependencies.cmake` downloads: glslang,
SPIRV-Cross (Apache License 2.0) and nlohmann/json (MIT License). Their licence texts must be added
before the DLL is distributed.
