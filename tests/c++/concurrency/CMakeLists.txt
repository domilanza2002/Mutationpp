# Cold-start regressions each run in a fresh process.
foreach(name equilibrium caloric_transport globals unit_defaults errors)
    add_executable(concurrency_${name} ${name}.cpp)
    target_compile_features(concurrency_${name} PRIVATE cxx_std_14)
    target_link_libraries(concurrency_${name} PRIVATE mutation++ Threads::Threads)
endforeach()

# Isolate working directories because temporary file names are process-local.
function(mpp_concurrency_test name target)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${name}")
    add_test(NAME concurrency_${name} COMMAND ${target} ${ARGN})
    set_tests_properties(concurrency_${name} PROPERTIES
        TIMEOUT 60 LABELS concurrency
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${name}")
endfunction()

foreach(workers 1 2 4 8)
    foreach(catalog same mixed rrho)
        mpp_concurrency_test(equilibrium_${catalog}_${workers}
            concurrency_equilibrium unlocked ${workers} 20 ${catalog})
    endforeach()
    foreach(operation 2t transport)
        mpp_concurrency_test(${operation}_${workers}
            concurrency_caloric_transport unlocked ${workers} 20 mixed ${operation})
    endforeach()
    foreach(operation elements arrhenius errors references temporary)
        mpp_concurrency_test(${operation}_${workers}
            concurrency_globals ${operation} ${workers} 100)
    endforeach()
endforeach()
mpp_concurrency_test(unit_defaults concurrency_unit_defaults "${CMAKE_CURRENT_SOURCE_DIR}/mechanisms")
foreach(mode copy transfer)
    mpp_concurrency_test(error_${mode} concurrency_errors ${mode})
endforeach()
foreach(mode native foreign)
    if(mode STREQUAL "native")
        set(expected 1)
        set(marker ACTUAL_NATIVE_MARKER)
    else()
        set(expected 73)
        set(marker PREVIOUS_HANDLER_MARKER)
    endif()
    add_test(NAME concurrency_error_${mode} COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:concurrency_errors>" "-DMODE=${mode}"
        "-DEXPECTED=${expected}" "-DMARKER=${marker}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckTermination.cmake")
    set_tests_properties(concurrency_error_${mode} PROPERTIES TIMEOUT 20 LABELS concurrency)
endforeach()
