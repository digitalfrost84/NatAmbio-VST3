if(NOT DEFINED INPUT_CPP OR NOT DEFINED INPUT_HPP OR NOT DEFINED OUTPUT_DIR)
    message(FATAL_ERROR "PrepareNaeOracle requires INPUT_CPP, INPUT_HPP, and OUTPUT_DIR")
endif()

file(READ "${INPUT_CPP}" cpp)
file(READ "${INPUT_HPP}" hpp)

function(require_anchor content anchor description)
    string(FIND "${content}" "${anchor}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Upstream NAE sync adapter anchor not found: ${description}")
    endif()
endfunction()

set(hpp_semaphore "  sem_t semaphore;")
set(hpp_signal "  void signal(void);")
require_anchor("${hpp}" "${hpp_semaphore}" "NAE semaphore member")
require_anchor("${hpp}" "${hpp_signal}" "NAE signal declaration")
string(REPLACE "${hpp_semaphore}"
               "${hpp_semaphore}\n  // Test-only completion barrier; DSP arithmetic is unchanged.\n  sem_t completion;"
               hpp "${hpp}")
string(REPLACE "${hpp_signal}" "${hpp_signal}\n  void wait(void);" hpp "${hpp}")

set(cpp_include "#include \"nae.hpp\"")
set(cpp_destroy "  sem_destroy(&semaphore);")
set(cpp_init "  sem_init(&semaphore, 0, 0);")
set(cpp_thr "void NAE::thr_process(void)")
set(cpp_unlock "    pthread_mutex_unlock(&mutex);")
require_anchor("${cpp}" "${cpp_include}" "NAE include")
require_anchor("${cpp}" "${cpp_destroy}" "semaphore destruction")
require_anchor("${cpp}" "${cpp_init}" "semaphore initialization")
require_anchor("${cpp}" "${cpp_thr}" "worker entry point")
require_anchor("${cpp}" "${cpp_unlock}" "worker completion point")

string(REPLACE "${cpp_include}" "${cpp_include}\n#include <cerrno>" cpp "${cpp}")
string(REPLACE "${cpp_destroy}" "${cpp_destroy}\n  sem_destroy(&completion);" cpp "${cpp}")
string(REPLACE "${cpp_init}" "${cpp_init}\n  sem_init(&completion, 0, 0);" cpp "${cpp}")
string(REPLACE "${cpp_thr}"
               "void NAE::wait(void)\n{\n  while (sem_wait(&completion) != 0 && errno == EINTR) {\n  }\n}\n\n${cpp_thr}"
               cpp "${cpp}")
string(REPLACE "${cpp_unlock}" "${cpp_unlock}\n    sem_post(&completion);" cpp "${cpp}")

file(MAKE_DIRECTORY "${OUTPUT_DIR}")
file(WRITE "${OUTPUT_DIR}/nae.hpp" "${hpp}")
file(WRITE "${OUTPUT_DIR}/nae.cpp" "${cpp}")
