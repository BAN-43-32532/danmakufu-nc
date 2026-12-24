# Keep Windows video and HID/XInput, without SDL's legacy DirectInput backend.
foreach(feature IN ITEMS STATIC DISABLE_INSTALL VIDEO EVENTS JOYSTICK HIDAPI XINPUT VULKAN DIALOG)
    set(SDL_${feature} ON CACHE BOOL "" FORCE)
endforeach()
foreach(feature IN ITEMS SHARED TEST_LIBRARY TESTS EXAMPLES INSTALL AUDIO RENDER GPU CAMERA DIRECTX
        HAPTIC POWER SENSOR TRAY OPENGL OPENGLES DUMMYVIDEO OFFSCREEN VIRTUAL_JOYSTICK)
    set(SDL_${feature} OFF CACHE BOOL "" FORCE)
endforeach()
dnc_dependency(SDL3 libsdl-org/SDL 4efb4a0d95e8187a77f2574d197e6843e483c5bf
    GIT_SUBMODULES "")
target_compile_definitions(SDL3-static PRIVATE SDL_LEAN_AND_MEAN SDL_DISABLE_STB SDL_dynapi_h_ SDL_DYNAMIC_API=0)
add_library(dnc_sdl3_headers INTERFACE)
add_library(dnc::sdl3_headers ALIAS dnc_sdl3_headers)
target_include_directories(dnc_sdl3_headers SYSTEM INTERFACE "${SDL3_SOURCE_DIR}/include")
add_library(dnc_vulkan_headers INTERFACE)
add_library(dnc::vulkan_headers ALIAS dnc_vulkan_headers)
target_include_directories(dnc_vulkan_headers SYSTEM INTERFACE "${SDL3_SOURCE_DIR}/src/video/khronos")
