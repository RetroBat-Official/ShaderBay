# Guidance for AI agents

General guidance for the AI agents of anyone who contributes to this project. `README.md` explains how to build and use it.

## The project

ShaderBay is a native Windows library that shows a game with a RetroArch shader, for the emulators that do not accept shaders. It captures the window of the emulator and draws it again in a window placed just above it. It is a DLL with a C interface, which a host program loads, and an executable over that DLL. RetroBat's EmulatorLauncher, in C#, is an example of a host program. The engine comes from ShaderGlass.

| Path | Content |
|---|---|
| `include/Api.h` | Public C interface, and the only reference for it |
| `src/api/` | Exported functions |
| `src/core/` | Results, log, settings file, COM |
| `src/capture/` | Capture of the game window |
| `src/layout/` | Search of the image and of its pixel size, opening of the bezel |
| `src/output/` | Session and its render thread, output window, compilation thread |
| `src/engine/` | Files that come from ShaderGlass. Its `README.md` lists their origin and changes |
| `src/cli/` | Executable, a thin layer over the DLL |
| `tests/` | Tests of the DLL, of the measures and of the settings file |
| `resources/` | Icon of the executable, and its SVG sources |
| `cmake/` | Product name and version, pinned dependency, generated files, example settings |

## Discuss before you change

Ask the person you work for, and open an issue first, for changes to:

- the public C interface or the meaning of a return code, because host programs depend on them;
- the name of the product, the dependencies, the licence and the supported Windows versions;
- the principle: the game is captured, and nothing is injected in the emulator.

Keep changes focused. Report unrelated problems instead of fixing them in the same change.

## Code

- C++20, x64, built with CMake. Code, comments, messages and commits are in English. Save files as UTF-8.
- The name of the product is defined once, in `cmake/ProductInfo.cmake`. The code uses neutral names: do not write the product name in the names of source files, functions, constants or namespaces, nor as fixed text. Use `PRODUCT_NAME` from `Product.h`. Do not hardcode paths.
- No exception may cross the C interface. Return a code and make the reason available through `Shader_GetLastError`.
- State who owns every pointer that crosses the interface, its encoding and its calling convention.
- A failure must never stop the game or hide it: remove the output window, return a code and write the reason to the log. Until the image is measured, the game stays visible as it is.
- The output window never takes the focus, lets the mouse through, and stays just above the game, never above the bezel or other programs.
- Never make the render thread wait: compile, and read the captured images, on other threads.
- Only the thread that owns the Direct3D device context may use it.
- The GLSL compiler keeps data for each thread. Compile on the single thread of `PresetCompiler`.
- A dark scene or black borders must not change the measured area. Any change to the rules of `src/layout/` needs a test.
- In `src/engine/`, keep changes small, and list them in its `README.md`.

## Checks

- Build in Release x64 without new warnings and run `ctest`. Some tests show small windows for a few seconds and read the screen: do not cover them.
- `layout_tests <file.png>...` also measures captures of a game window.
- For a change to the capture, the measures or the output window, also test in a real game, in full screen: with a bezel, with a change of resolution, and at the exit of the game.
- Say what you ran and what it returned. "It compiles", "it is tested" and "it works" are three different claims.

## Never commit

- ROMs, or captures of games. Tests use invented pictures.
- Code or shaders whose licence is not compatible with the GPLv3 or not known.
- Credentials, personal names or personal paths.
- Generated files and logs. Put them under `build/`, which Git ignores.
