# Writes build_info.cpp with the commit and the build's date, at every build (add_custom_target in CMakeLists.txt), so
# a tester's title bar says exactly what they run. configure_file leaves the file alone when nothing changed, so an
# unchanged commit on the same day rebuilds nothing.
execute_process(COMMAND git rev-parse --short=9 HEAD WORKING_DIRECTORY "${SRC}" OUTPUT_VARIABLE PF_COMMIT
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE rc)
if (NOT rc EQUAL 0)
  set(PF_COMMIT "")  # (a source archive: no git)
else()
  # (tracked files only: build folders and a tester's own scripts are not changes to the source)
  execute_process(COMMAND git status --porcelain --untracked-files=no WORKING_DIRECTORY "${SRC}"
                  OUTPUT_VARIABLE dirty OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if (dirty)
    string(APPEND PF_COMMIT "+")
  endif()
endif()
string(TIMESTAMP PF_BUILD_DATE "%Y-%m-%d" UTC)
configure_file("${IN}" "${OUT}" @ONLY)
