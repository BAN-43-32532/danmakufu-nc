function(dnc_configure_gui_app target description rc_file ico_file)
    message(FATAL_ERROR "GUI support for ${CMAKE_SYSTEM_NAME} is not implemented")
endfunction()
message(FATAL_ERROR "dnc currently requires Windows x64")
