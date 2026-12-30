# Git resolves linked worktrees, packed references and tracked changes.
execute_process(COMMAND "${git}" rev-parse --verify HEAD WORKING_DIRECTORY "${root}"
    OUTPUT_VARIABLE hash OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE result ERROR_QUIET)
execute_process(COMMAND "${git}" status --porcelain WORKING_DIRECTORY "${root}"
    OUTPUT_VARIABLE changes OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
string(COMPARE EQUAL "${changes}" "" clean)
set(suffix_0 "-dirty")
string(COMPARE EQUAL "${result}" "0" valid)
set(commit_0 unknown)
set(commit_1 "${hash}${suffix_${clean}}")
set(commit "${commit_${valid}}")
configure_file("${CMAKE_CURRENT_LIST_DIR}/version.h.in" "${out}" @ONLY NEWLINE_STYLE LF)
