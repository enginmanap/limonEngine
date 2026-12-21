# Run with cmake -P, macOS only. The lib-dynload modules of a Homebrew Python link to Homebrew's
# libraries by absolute path (/opt/homebrew/opt/openssl@3/lib/libssl.3.dylib etc.), so they fail to
# import on a machine without Homebrew. Copies those libraries, and the ones they need, into
# lib-dynload and rewrites the modules and the copies to load them from @loader_path, which is the
# folder of the module or library that loads them. On macOS every library records the exact file it
# was linked against, so these copies are only used by the modules, never by system libraries.
# Runs once, when the bundle is created: the modules are rewritten in place.
# Inputs: DYLIBBUNDLER, CODESIGN, DYNLOAD_DIR

file(GLOB PY_MODULES "${DYNLOAD_DIR}/*.so")
set(PY_FIX_ARGS "")
foreach(PY_MODULE ${PY_MODULES})
    list(APPEND PY_FIX_ARGS -x "${PY_MODULE}")
endforeach()
if(NOT PY_FIX_ARGS)
    return()
endif()

#where dylibbundler looks for a library a module names without a usable path
foreach(PY_SEARCH_DIR "/opt/homebrew/lib" "/usr/local/lib")
    if(IS_DIRECTORY "${PY_SEARCH_DIR}")
        list(APPEND PY_FIX_ARGS -s "${PY_SEARCH_DIR}")
    endif()
endforeach()

#dylibbundler asks on stdin for a library it can't find and asks again until it gets an answer,
#so an empty stdin would loop forever. quit makes it fail instead
file(WRITE "${DYNLOAD_DIR}/.dylibbundler_stdin" "quit\n")
execute_process(COMMAND "${DYLIBBUNDLER}" --bundle-deps --overwrite-files
            ${PY_FIX_ARGS}
            --dest-dir "${DYNLOAD_DIR}"
            --install-path "@loader_path/"
        INPUT_FILE "${DYNLOAD_DIR}/.dylibbundler_stdin"
        RESULT_VARIABLE PY_BUNDLER_RESULT)
file(REMOVE "${DYNLOAD_DIR}/.dylibbundler_stdin")
if(NOT PY_BUNDLER_RESULT EQUAL 0)
    message(FATAL_ERROR "dylibbundler failed on the Python modules in ${DYNLOAD_DIR}")
endif()

#rewriting install names breaks the signature, and macOS kills a process that loads an arm64 binary
#with a broken one. An ad hoc signature is enough to load it
file(GLOB PY_REWRITTEN "${DYNLOAD_DIR}/*.so" "${DYNLOAD_DIR}/*.dylib")
foreach(PY_BINARY ${PY_REWRITTEN})
    execute_process(COMMAND "${CODESIGN}" --force --sign - "${PY_BINARY}"
            RESULT_VARIABLE PY_SIGN_RESULT)
    if(NOT PY_SIGN_RESULT EQUAL 0)
        message(FATAL_ERROR "codesign failed on ${PY_BINARY}")
    endif()
endforeach()
