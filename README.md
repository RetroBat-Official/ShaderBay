# ShaderBay

Native Windows library that shows a game with a RetroArch shader, for the emulators that do not
accept shaders. It captures the window of the game and draws it again in a window placed over it.
Nothing is injected in the emulator.

It is a DLL with a C interface, described in `include/Api.h`, and a command-line program to try it.
The engine comes from [ShaderGlass](https://github.com/mausimus/ShaderGlass).

## Status

Early development. It works in a first game, on one Windows 11 machine: Akumajou Dracula for the
X68000, in XM6 Pro.

- `.slangp` and `.slang` presets. `.glslp` files are not supported.
- The position of the image and the size of its pixels are measured, or given by the caller. The
  measure needs a centered image on pure black, enlarged by a whole number of at least 2, not smoothed.
- The largest presets, such as Mega Bezel, can take more than a minute to start the first time.
  The compiled shaders can be kept in a folder (`--cache`), to start faster the next times.

## Build

Requirements: Visual Studio 2022 or 2026 with "Desktop development with C++", a Windows 11 SDK
(tested with 10.0.26100), and CMake 3.25 or newer, 4.2 or newer for Visual Studio 2026. If PowerShell
does not find CMake, use "Developer PowerShell for VS", from the Start menu.

Download the pinned dependency once (about 100 MB), into `build/deps`:

```powershell
cmake -P cmake/RestoreDependencies.cmake
```

Then, with Visual Studio 2026 (replace 2026 with 2022 for the other version, which was not tested):

```powershell
cmake --preset windows-x64-vs2026
cmake --build --preset windows-x64-vs2026-release
ctest --test-dir build/windows-x64-vs2026 -C Release -j 3 --output-on-failure
```

The tests show three small windows for a few seconds. They read the screen: do not cover them.

## Use

Start the game first, then for example:

```powershell
ShaderBay.exe --process XM6 --preset "D:\path\to\crt-geom.slangp" --aspect 4:3 --bezel "D:\path\to\bezel.png" --modes 256x256,512x512,768x512
```

The image is found in the window of the game, then drawn in 4:3 in the transparent opening of the
bezel. The program does not display the bezel itself. The game stays visible without the shader
until its image is known.

`--modes` lists the video modes of the machine, here the X68000. Many games draw pure black, like the
surroundings of the image: without the modes, the borders of such an image cannot be found.

`--crop`, `--pixel-size` and `--dest` replace the measure when it is not possible. Start the program
without arguments to see every option.

## Settings

`ShaderBay.ini`, next to the DLL, is optional. Its values replace the choices of the host, for every
game: shape of the image, margin, size of the pixels, time between two measures, cache and log. The
build writes `ShaderBay.example.ini`, that describes them. A wrong line is ignored, and reported in
the log.

## Licence

GNU General Public License v3.0, see `LICENSE`. `src/engine/README.md` lists the code of others.
