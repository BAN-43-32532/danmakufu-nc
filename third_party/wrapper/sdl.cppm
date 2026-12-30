module;
#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_time.h>
#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_loadso.h>
#include <SDL3/SDL_locale.h>
#include <SDL3/SDL_vulkan.h>
#include <SDL3/SDL_messagebox.h>
#include <SDL3/SDL_misc.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

export module dnc.vendor.sdl;

export {
  using ::SDL_AddTimer;
  using ::SDL_APP_CONTINUE;
  using ::SDL_APP_FAILURE;
  using ::SDL_APP_SUCCESS;
  using ::SDL_AppResult;
  using ::SDL_CloseGamepad;
  using ::SDL_CreateProcess;
  using ::SDL_CreateWindow;
  using ::SDL_DateTime;
  using ::SDL_Delay;
  using ::SDL_DelayNS;
  using ::SDL_DestroyProcess;
  using ::SDL_DestroyWindow;
  using ::SDL_DialogFileFilter;
  using ::SDL_Event;
  using ::SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED;
  using ::SDL_EVENT_DISPLAY_USABLE_BOUNDS_CHANGED;
  using ::SDL_EVENT_DROP_BEGIN;
  using ::SDL_EVENT_DROP_COMPLETE;
  using ::SDL_EVENT_DROP_FILE;
  using ::SDL_EVENT_GAMEPAD_ADDED;
  using ::SDL_EVENT_GAMEPAD_AXIS_MOTION;
  using ::SDL_EVENT_GAMEPAD_BUTTON_DOWN;
  using ::SDL_EVENT_GAMEPAD_BUTTON_UP;
  using ::SDL_EVENT_GAMEPAD_REMOVED;
  using ::SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED;
  using ::SDL_EVENT_JOYSTICK_AXIS_MOTION;
  using ::SDL_EVENT_JOYSTICK_BUTTON_DOWN;
  using ::SDL_EVENT_KEY_DOWN;
  using ::SDL_EVENT_KEY_UP;
  using ::SDL_EVENT_MOUSE_BUTTON_DOWN;
  using ::SDL_EVENT_MOUSE_BUTTON_UP;
  using ::SDL_EVENT_MOUSE_MOTION;
  using ::SDL_EVENT_MOUSE_WHEEL;
  using ::SDL_EVENT_QUIT;
  using ::SDL_EVENT_SYSTEM_THEME_CHANGED;
  using ::SDL_EVENT_TEXT_INPUT;
  using ::SDL_EVENT_USER;
  using ::SDL_EVENT_WINDOW_CLOSE_REQUESTED;
  using ::SDL_EVENT_WINDOW_DISPLAY_CHANGED;
  using ::SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED;
  using ::SDL_EVENT_WINDOW_EXPOSED;
  using ::SDL_EVENT_WINDOW_FOCUS_GAINED;
  using ::SDL_EVENT_WINDOW_FOCUS_LOST;
  using ::SDL_EVENT_WINDOW_HDR_STATE_CHANGED;
  using ::SDL_EVENT_WINDOW_MOUSE_LEAVE;
  using ::SDL_EVENT_WINDOW_MOVED;
  using ::SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED;
  using ::SDL_free;
  using ::SDL_Gamepad;
  using ::SDL_GAMEPAD_AXIS_LEFTX;
  using ::SDL_GAMEPAD_AXIS_LEFTY;
  using ::SDL_GAMEPAD_BUTTON_COUNT;
  using ::SDL_GAMEPAD_BUTTON_DPAD_DOWN;
  using ::SDL_GAMEPAD_BUTTON_DPAD_LEFT;
  using ::SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
  using ::SDL_GAMEPAD_BUTTON_DPAD_UP;
  using ::SDL_GamepadButton;
  using ::SDL_GamepadConnected;
  using ::SDL_GetClipboardText;
  using ::SDL_GetCurrentDisplayMode;
  using ::SDL_GetCurrentTime;
  using ::SDL_GetDisplayContentScale;
  using ::SDL_GetDisplayForPoint;
  using ::SDL_GetDisplayForWindow;
  using ::SDL_GetDisplayUsableBounds;
  using ::SDL_getenv;
  using ::SDL_GetEnvironment;
  using ::SDL_GetEnvironmentVariable;
  using ::SDL_GetError;
  using ::SDL_GetGamepadAxis;
  using ::SDL_GetGamepadButton;
  using ::SDL_GetGamepadFromID;
  using ::SDL_GetGamepadID;
  using ::SDL_GetGamepadName;
  using ::SDL_GetGamepads;
  using ::SDL_GetGlobalMouseState;
  using ::SDL_GetKeyboardFocus;
  using ::SDL_GetMouseState;
  using ::SDL_GetPathInfo;
  using ::SDL_GetPerformanceCounter;
  using ::SDL_GetPerformanceFrequency;
  using ::SDL_GetPointerProperty;
  using ::SDL_GetPreferredLocales;
  using ::SDL_GetPrimaryDisplay;
  using ::SDL_GetSystemTheme;
  using ::SDL_GetThreadState;
  using ::SDL_GetTicks;
  using ::SDL_GetWindowBordersSize;
  using ::SDL_GetWindowDisplayScale;
  using ::SDL_GetWindowFlags;
  using ::SDL_GetWindowFromID;
  using ::SDL_GetWindowID;
  using ::SDL_GetWindowPixelDensity;
  using ::SDL_GetWindowProperties;
  using ::SDL_GetWindowSize;
  using ::SDL_GetWindowSizeInPixels;
  using ::SDL_GL_CONTEXT_MAJOR_VERSION;
  using ::SDL_GL_CONTEXT_MINOR_VERSION;
  using ::SDL_GL_CONTEXT_PROFILE_MASK;
  using ::SDL_GL_CreateContext;
  using ::SDL_GL_DEPTH_SIZE;
  using ::SDL_GL_DestroyContext;
  using ::SDL_GL_MakeCurrent;
  using ::SDL_GL_SetAttribute;
  using ::SDL_GL_SetSwapInterval;
  using ::SDL_GL_STENCIL_SIZE;
  using ::SDL_GL_SwapWindow;
  using ::SDL_GLContext;
  using ::SDL_HideCursor;
  using ::SDL_HideWindow;
  using ::SDL_HINT_OVERRIDE;
  using ::SDL_Init;
  using ::SDL_InitSubSystem;
  using ::SDL_JoystickID;
  using ::SDL_LoadFunction;
  using ::SDL_LoadObject;
  using ::SDL_Log;
  using ::SDL_MessageBoxButtonData;
  using ::SDL_MessageBoxData;
  using ::SDL_MOUSEWHEEL_FLIPPED;
  using ::SDL_OpenGamepad;
  using ::SDL_OpenURL;
  using ::SDL_PathInfo;
  using ::SDL_Point;
  using ::SDL_PollEvent;
  using ::SDL_Process;
  using ::SDL_PushEvent;
  using ::SDL_QuitSubSystem;
  using ::SDL_ReadProcess;
  using ::SDL_Rect;
  using ::SDL_RemoveTimer;
  using ::SDL_Scancode;
  using ::SDL_SCANCODE_0;
  using ::SDL_SCANCODE_1;
  using ::SDL_SCANCODE_9;
  using ::SDL_SCANCODE_A;
  using ::SDL_SCANCODE_APOSTROPHE;
  using ::SDL_SCANCODE_APPLICATION;
  using ::SDL_SCANCODE_BACKSLASH;
  using ::SDL_SCANCODE_BACKSPACE;
  using ::SDL_SCANCODE_CAPSLOCK;
  using ::SDL_SCANCODE_COMMA;
  using ::SDL_SCANCODE_DELETE;
  using ::SDL_SCANCODE_DOWN;
  using ::SDL_SCANCODE_END;
  using ::SDL_SCANCODE_EQUALS;
  using ::SDL_SCANCODE_ESCAPE;
  using ::SDL_SCANCODE_F1;
  using ::SDL_SCANCODE_F12;
  using ::SDL_SCANCODE_F13;
  using ::SDL_SCANCODE_F24;
  using ::SDL_SCANCODE_F3;
  using ::SDL_SCANCODE_GRAVE;
  using ::SDL_SCANCODE_HOME;
  using ::SDL_SCANCODE_INSERT;
  using ::SDL_SCANCODE_KP_0;
  using ::SDL_SCANCODE_KP_1;
  using ::SDL_SCANCODE_KP_9;
  using ::SDL_SCANCODE_KP_DIVIDE;
  using ::SDL_SCANCODE_KP_ENTER;
  using ::SDL_SCANCODE_KP_EQUALS;
  using ::SDL_SCANCODE_KP_MINUS;
  using ::SDL_SCANCODE_KP_MULTIPLY;
  using ::SDL_SCANCODE_KP_PERIOD;
  using ::SDL_SCANCODE_KP_PLUS;
  using ::SDL_SCANCODE_LALT;
  using ::SDL_SCANCODE_LCTRL;
  using ::SDL_SCANCODE_LEFT;
  using ::SDL_SCANCODE_LEFTBRACKET;
  using ::SDL_SCANCODE_LGUI;
  using ::SDL_SCANCODE_LSHIFT;
  using ::SDL_SCANCODE_MINUS;
  using ::SDL_SCANCODE_NUMLOCKCLEAR;
  using ::SDL_SCANCODE_PAGEDOWN;
  using ::SDL_SCANCODE_PAGEUP;
  using ::SDL_SCANCODE_PAUSE;
  using ::SDL_SCANCODE_PERIOD;
  using ::SDL_SCANCODE_PRINTSCREEN;
  using ::SDL_SCANCODE_RALT;
  using ::SDL_SCANCODE_RCTRL;
  using ::SDL_SCANCODE_RETURN;
  using ::SDL_SCANCODE_RGUI;
  using ::SDL_SCANCODE_RIGHT;
  using ::SDL_SCANCODE_RIGHTBRACKET;
  using ::SDL_SCANCODE_RSHIFT;
  using ::SDL_SCANCODE_SCROLLLOCK;
  using ::SDL_SCANCODE_SEMICOLON;
  using ::SDL_SCANCODE_SLASH;
  using ::SDL_SCANCODE_SPACE;
  using ::SDL_SCANCODE_TAB;
  using ::SDL_SCANCODE_UP;
  using ::SDL_SCANCODE_Z;
  using ::SDL_SetClipboardText;
  using ::SDL_SetHint;
  using ::SDL_SetHintWithPriority;
  using ::SDL_SetWindowFullscreen;
  using ::SDL_SetWindowMinimumSize;
  using ::SDL_SetWindowPosition;
  using ::SDL_SetWindowSize;
  using ::SDL_SetWindowTitle;
  using ::SDL_SharedObject;
  using ::SDL_ShowCursor;
  using ::SDL_ShowMessageBox;
  using ::SDL_ShowOpenFileDialog;
  using ::SDL_ShowOpenFolderDialog;
  using ::SDL_ShowSaveFileDialog;
  using ::SDL_ShowWindow;
  using ::SDL_StartTextInput;
  using ::SDL_StopTextInput;
  using ::SDL_strcasecmp;
  using ::SDL_SYSTEM_THEME_DARK;
  using ::SDL_Thread;
  using ::SDL_THREAD_COMPLETE;
  using ::SDL_Time;
  using ::SDL_TimerID;
  using ::SDL_TimeToDateTime;
  using ::SDL_UnloadObject;
  using ::SDL_Vulkan_CreateSurface;
  using ::SDL_Vulkan_GetInstanceExtensions;
  using ::SDL_Vulkan_GetVkGetInstanceProcAddr;
  using ::SDL_Vulkan_LoadLibrary;
  using ::SDL_Vulkan_UnloadLibrary;
  using ::SDL_WaitThread;
  using ::SDL_WasInit;
  using ::SDL_Window;
  using ::Uint32;
}

// Capture SDL macros while the platform definitions are visible.
export namespace sdl {
// Set the initial display before the window manager chooses its DPI.
inline auto create_on_display(char const* title, int width, int height, SDL_WindowFlags flags, SDL_DisplayID display)
  -> SDL_Window* {
  auto const props = SDL_CreateProperties();
  if (!props) return nullptr;
  auto const center = SDL_WINDOWPOS_CENTERED_DISPLAY(display);
  auto const ready  = SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title)
                   && SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, width)
                   && SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, height)
                   && SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, center)
                   && SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, center)
                   && SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, static_cast<Sint64>(flags));
  auto*      window = ready ? SDL_CreateWindowWithProperties(props) : nullptr;
  SDL_DestroyProperties(props);
  return window;
}

inline constexpr int gl_core = SDL_GL_CONTEXT_PROFILE_CORE;
inline constexpr int gl_es = SDL_GL_CONTEXT_PROFILE_ES;
inline constexpr auto window_opengl = SDL_WINDOW_OPENGL;
inline constexpr auto button_left = SDL_BUTTON_LEFT;
inline constexpr auto button_middle = SDL_BUTTON_MIDDLE;
inline constexpr auto button_right = SDL_BUTTON_RIGHT;
inline constexpr auto button_x1 = SDL_BUTTON_X1;
inline constexpr auto button_x2 = SDL_BUTTON_X2;
inline constexpr auto hint_main_callback_rate = SDL_HINT_MAIN_CALLBACK_RATE;
inline constexpr auto hint_windows_raw_keyboard = SDL_HINT_WINDOWS_RAW_KEYBOARD;
inline constexpr auto init_gamepad = SDL_INIT_GAMEPAD;
inline constexpr auto init_video = SDL_INIT_VIDEO;
inline constexpr auto kmod_alt = SDL_KMOD_ALT;
inline constexpr auto kmod_ctrl = SDL_KMOD_CTRL;
inline constexpr auto kmod_gui = SDL_KMOD_GUI;
inline constexpr auto kmod_shift = SDL_KMOD_SHIFT;
inline constexpr auto messagebox_button_escapekey_default = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
inline constexpr auto messagebox_button_returnkey_default = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
inline constexpr auto messagebox_error = SDL_MESSAGEBOX_ERROR;
inline constexpr auto prop_window_win32_hwnd_pointer = SDL_PROP_WINDOW_WIN32_HWND_POINTER;
inline constexpr auto windowpos_centered = SDL_WINDOWPOS_CENTERED;
inline constexpr auto window_fullscreen = SDL_WINDOW_FULLSCREEN;
inline constexpr auto window_hidden = SDL_WINDOW_HIDDEN;
inline constexpr auto window_high_pixel_density = SDL_WINDOW_HIGH_PIXEL_DENSITY;
inline constexpr auto window_minimized = SDL_WINDOW_MINIMIZED;
inline constexpr auto window_resizable = SDL_WINDOW_RESIZABLE;

// Keep SDL's platform-specific thread startup and shutdown hooks.
inline auto create_thread(SDL_ThreadFunction fn, char const* name, void* data) -> SDL_Thread* {
  return SDL_CreateThread(fn, name, data);
}
}  // namespace sdl
