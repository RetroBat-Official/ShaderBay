#pragma once

// C interface of the DLL. It draws the window of a game again, with a RetroArch shader, in a
// window placed over it. The game is only captured: nothing is injected in it.
//
// The window is just above that of the game, never above the other windows: a bezel, the dialogs
// of the emulator and the other programs stay in front of it. It lets the mouse through and never
// takes the focus. The host must give the focus to the game itself.
//
// - Every function returns one of the SHADER_* codes, uses __cdecl and never throws.
// - Strings are UTF-16. The caller owns every buffer, and the DLL keeps no pointer to it.
//   Sizes are in characters and include the final zero. A buffer that is too small
//   gives SHADER_BAD_ARGUMENT and an empty string, except for Shader_GetLastError.
// - Windows (HWND) are passed as void*, and stay owned by the caller.
// - The functions can be called from any thread and any COM apartment, but not from DllMain.
// - There is one session at a time in a process.
// - Keep the DLL loaded until the process ends: do not call FreeLibrary.
// - Positions are physical pixels, whatever the DPI awareness of the caller.
// - An optional settings file of the user, next to the DLL and with its name (.ini), is read at
//   the first call. Its values replace those of the host, see cmake/Settings.ini.in.

#include <wchar.h>

#ifdef SHADER_EXPORTS
    #define SHADER_API __declspec(dllexport)
#else
    #define SHADER_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

// The executable returns the same values.
enum
{
    SHADER_OK = 0,
    SHADER_UNSUPPORTED_WINDOWS = 10, // Windows cannot capture a window
    SHADER_NOT_RUNNING = 20,         // no session, or it ended: the game was closed, or a failure
    SHADER_ALREADY_RUNNING = 21,     // stop the current session first
    SHADER_NOT_DISPLAYED = 22,       // no image is displayed yet
    SHADER_WINDOW_NOT_FOUND = 30,    // the window of the game does not exist
    SHADER_CAPTURE_FAILED = 31,      // Windows gives no image of the game
    SHADER_GRAPHICS_FAILED = 32,     // Direct3D failure
    SHADER_PRESET_NOT_FOUND = 40,    // the preset, or a file that it uses, does not exist
    SHADER_PRESET_FAILED = 41,       // the preset cannot be compiled or used
    SHADER_BAD_ARGUMENT = 60,
    SHADER_INTERNAL = 99
};

enum
{
    SHADER_LOG_ERROR = 0,
    SHADER_LOG_WARNING = 1,
    SHADER_LOG_INFO = 2,
    SHADER_LOG_DEBUG = 3
};

// Positions are relative to the client area of the game window.
typedef struct ShaderLayout
{
    // Image of the emulated screen, without the borders that the emulator adds.
    int cropLeft;
    int cropTop;
    int cropWidth;
    int cropHeight;

    // Screen pixels per emulated pixel in this image. A CRT shader needs the exact value.
    float pixelSize;

    // Where to draw the image. Its proportions can differ from those of the crop.
    // The rest of the window is black.
    int destLeft;
    int destTop;
    int destWidth;
    int destHeight;
} ShaderLayout;

// Resolution of a video mode of the emulated machine.
typedef struct ShaderMode
{
    int width;
    int height;
} ShaderMode;

// How to place an image that the DLL measures itself.
typedef struct ShaderAutoLayout
{
    // Proportions of the displayed image, for example 4 and 3.
    int aspectWidth;
    int aspectHeight;

    // Screen pixels per emulated pixel, or 0 to measure it. A smoothed image, or one that is not
    // enlarged by a whole number of at least 2, cannot be measured: it is never displayed with 0.
    float pixelSize;

    // Picture with a transparent opening in its middle, where the image must fit. It is
    // stretched to the client area of the game, as the host must display it: the DLL does not
    // display it. Null: the image fills the height or the width of the window.
    const wchar_t* bezelPath;

    // Video modes of the machine, at most 64, or null and 0. The black parts of a game can be the
    // same as the surroundings of its image: only these modes then tell where it ends. The
    // emulator must center them, and enlarge them by the largest whole number that fits in the
    // window. A mode that is not in the list is measured as without a list.
    const ShaderMode* modes;
    int modeCount;
} ShaderAutoLayout;

// Starts or stops logging to a file. A null path stops it. The folder must exist.
// If the file cannot be opened, returns SHADER_BAD_ARGUMENT; everything else still works.
SHADER_API int __cdecl Shader_SetLog(const wchar_t* path, int level);

// Starts to capture a window. Nothing is displayed until Shader_LoadPreset succeeds.
SHADER_API int __cdecl Shader_Start(void* gameWindow);

// Folder where the compiled shaders are kept, to start faster the next times. It is created if
// needed, and nothing is ever deleted from it. Null, which is the default: they are not kept.
SHADER_API int __cdecl Shader_SetCacheFolder(const wchar_t* path);

// Optional: starts to compile a preset, and returns immediately. It can be called before
// Shader_Start, for example while the game starts. The next Shader_LoadPreset with the same path
// uses it, and gives the result of the compilation.
SHADER_API int __cdecl Shader_PreparePreset(const wchar_t* path);

// Compiles a .slangp or .slang file, and returns when its first image is displayed, or ready if
// the layout is automatic and the image of the game is not measured yet. This takes a
// few seconds, or more than a minute for the largest presets. Meanwhile, the other functions can
// be called from other threads, and the previous preset stays displayed. It also stays after a failure.
SHADER_API int __cdecl Shader_LoadPreset(const wchar_t* path);

// Can be called before or after Shader_LoadPreset, and at any time during the game.
// Null, which is the default: the whole window, with one screen pixel per emulated pixel.
SHADER_API int __cdecl Shader_SetLayout(const ShaderLayout* layout);

// Replaces Shader_SetLayout, at any time too: the DLL finds the image in the window, and follows
// its changes during the game. The image must be centered, and surrounded by pure black.
// The game stays visible without the shader until its image is known.
// After a failure, for example with a bezel that cannot be read, the previous layout is kept.
SHADER_API int __cdecl Shader_SetAutoLayout(const ShaderAutoLayout* layout);

// Gives the layout of the displayed image. SHADER_NOT_DISPLAYED if there is none yet.
// This function does not change the text of Shader_GetLastError.
SHADER_API int __cdecl Shader_GetLayout(ShaderLayout* layout);

// SHADER_OK while the session is alive. Otherwise SHADER_NOT_RUNNING, and Shader_GetLastError
// tells why it ended. fps can be null. It is 0 until a preset has been displayed for a second.
SHADER_API int __cdecl Shader_GetStatus(float* fps);

// Removes the image and ends the capture. SHADER_OK if nothing is running.
SHADER_API int __cdecl Shader_Stop(void);

// Gives the reason of the last failure, in English. Empty after a success.
// It can contain compiler messages: give at least 4096 characters. A longer text is cut.
SHADER_API int __cdecl Shader_GetLastError(wchar_t* buffer, int bufferChars);

SHADER_API int __cdecl Shader_GetVersion(wchar_t* buffer, int bufferChars);

#ifdef __cplusplus
}
#endif
