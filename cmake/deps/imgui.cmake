dnc_dependency(imgui ocornut/imgui 1ddd7ee13d12cf2663ca175141e38398fab39711
    DOWNLOAD_ONLY YES)
add_library(imgui STATIC ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp)
set_target_properties(imgui PROPERTIES CXX_SCAN_FOR_MODULES OFF)
target_compile_options(imgui PRIVATE -fno-exceptions)
set(imgui_options IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_DEBUG_TOOLS
    IMGUI_DISABLE_WIN32_DEFAULT_CLIPBOARD_FUNCTIONS IMGUI_DISABLE_WIN32_DEFAULT_IME_FUNCTIONS)
target_compile_definitions(imgui PRIVATE ${imgui_options})
set_property(SOURCE third_party/wrappers/imgui.cppm APPEND PROPERTY COMPILE_DEFINITIONS ${imgui_options})
target_include_directories(imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}")
