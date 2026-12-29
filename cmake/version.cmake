execute_process(COMMAND "${git}" rev-parse --short=10 HEAD WORKING_DIRECTORY "${root}"
    OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE result ERROR_QUIET)
if(result EQUAL 0)
    execute_process(COMMAND "${git}" status --porcelain WORKING_DIRECTORY "${root}"
        OUTPUT_VARIABLE changes RESULT_VARIABLE result ERROR_QUIET)
    if(NOT changes STREQUAL "")
        string(APPEND commit "-dirty")
    endif()
endif()
if(NOT result EQUAL 0)
    set(commit unknown)
endif()
configure_file("${CMAKE_CURRENT_LIST_DIR}/version.h.in" "${out}" @ONLY NEWLINE_STYLE LF)
