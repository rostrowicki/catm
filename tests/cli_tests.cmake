# Usage: cmake -DCATM=<exe> -DTEST_DIR=<tests dir> -P cli_tests.cmake
string(ASCII 27 ESC)
set(SAMPLE "${TEST_DIR}/golden/elements.md")
set(failures 0)

function(expect_true msg)
  if(NOT (${ARGN}))
    message(SEND_ERROR "FAIL: ${msg}")
  endif()
endfunction()

function(run_catm expected_rc out_var err_var)
  execute_process(COMMAND ${CATM} ${ARGN}
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT rc STREQUAL "${expected_rc}")
    message(SEND_ERROR "FAIL: 'catm ${ARGN}' exit code ${rc}, expected ${expected_rc}\n${err}")
  endif()
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${err_var} "${err}" PARENT_SCOPE)
endfunction()

# AC1: piped output has no escape sequences; --color always does
run_catm(0 out err "${SAMPLE}")
string(FIND "${out}" "${ESC}" pos)
expect_true("piped output must not contain escape sequences" pos EQUAL -1)
run_catm(0 out err --color always "${SAMPLE}")
string(FIND "${out}" "${ESC}" pos)
expect_true("--color always must emit escape sequences" pos GREATER -1)
run_catm(0 out err --color always --no-color "${SAMPLE}")
string(FIND "${out}" "${ESC}" pos)
expect_true("--no-color wins over --color always" pos EQUAL -1)
set(ENV{NO_COLOR} "1")
run_catm(0 out err --color always "${SAMPLE}")
unset(ENV{NO_COLOR})
string(FIND "${out}" "${ESC}" pos)
expect_true("NO_COLOR disables styling" pos EQUAL -1)

# AC6: exit codes and error handling
run_catm(1 out err "${TEST_DIR}/does-not-exist.md")
expect_true("missing file is reported on stderr" err MATCHES "does-not-exist.md")
run_catm(1 out err "${TEST_DIR}/does-not-exist.md" "${SAMPLE}")
expect_true("processing continues after a failed file" out MATCHES "CATM Element Sample")
run_catm(1 out err "${TEST_DIR}")
expect_true("directory is an error" err MATCHES "directory")
run_catm(2 out err --bogus)
run_catm(2 out err --width abc "${SAMPLE}")
run_catm(2 out err --color maybe "${SAMPLE}")
run_catm(2 out err --theme nonexistent "${SAMPLE}")
run_catm(2 out err --watch "${SAMPLE}")
run_catm(2 out err --width)
run_catm(0 out err --help)
expect_true("--help prints usage" out MATCHES "Usage: catm")
run_catm(0 out err --version)
expect_true("--version prints version" out MATCHES "^catm [0-9]")

# multiple files get a header line each; stdin via '-'
run_catm(0 out err "${SAMPLE}" "${SAMPLE}")
expect_true("multi-file header line" out MATCHES "elements.md ")
execute_process(COMMAND ${CATM} --width 40 -
  INPUT_FILE "${SAMPLE}" RESULT_VARIABLE rc OUTPUT_VARIABLE out)
expect_true("stdin rendering succeeds" rc EQUAL 0)
expect_true("stdin content rendered" out MATCHES "CATM Element Sample")

# --width is honoured
run_catm(0 wide err --width 120 "${SAMPLE}")
run_catm(0 narrow err --width 30 "${SAMPLE}")
expect_true("--width changes layout" NOT wide STREQUAL narrow)
