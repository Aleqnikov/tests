function(check_sample name expected)
    execute_process(
        COMMAND "${VFY}" "${SAMPLES}/${name}.vfy"
        RESULT_VARIABLE status
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors
        TIMEOUT 60
    )
    if(NOT status STREQUAL "0" OR NOT output MATCHES "(^|\n)Verdict: ${expected}(\r?\n|$)")
        message(FATAL_ERROR "${name}.vfy expected ${expected}, exit status ${status}\n${output}${errors}")
    endif()

    if(expected STREQUAL "FAILED")
        string(REGEX MATCH "Counterexample file: ([^\r\n]+)" report_line "${output}")
        if(NOT report_line OR NOT EXISTS "${CMAKE_MATCH_1}")
            message(FATAL_ERROR "${name}.vfy produced no readable counterexample file\n${output}")
        endif()
    endif()
endfunction()

check_sample(gcd PROVED)
check_sample(simplify PROVED)
check_sample(derivative PROVED)
check_sample(wrong_gcd FAILED)
check_sample(wrong_simplify FAILED)
check_sample(wrong_derivative FAILED)
