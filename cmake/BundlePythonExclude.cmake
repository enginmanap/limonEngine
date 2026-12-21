# Run with cmake -P. Removes what the embedded Python doesn't need from the copied standard library, at any depth.
# A glob in the build command can't do it: cmake -E rm doesn't expand **, and on Windows make runs commands through
# cmd, which doesn't either, so nothing was removed there.
# Inputs: DIR

set(PY_EXCLUDED_DIRECTORIES test tests __pycache__ idlelib distutils tkinter turtledemo ensurepip venv pydoc_data
        unittest email html http xml)

file(GLOB_RECURSE PY_ALL_PATHS LIST_DIRECTORIES true "${DIR}/*")
set(PY_REMOVE "")
foreach(PY_PATH ${PY_ALL_PATHS})
    if(IS_DIRECTORY "${PY_PATH}")
        get_filename_component(PY_NAME "${PY_PATH}" NAME)
        if(PY_NAME IN_LIST PY_EXCLUDED_DIRECTORIES)
            list(APPEND PY_REMOVE "${PY_PATH}")
        endif()
    endif()
endforeach()
if(PY_REMOVE)
    file(REMOVE_RECURSE ${PY_REMOVE})
endif()

#compiled files of the build machine's own Python, the bundle step compiles its own after this
file(GLOB_RECURSE PY_BYTECODE "${DIR}/*.pyc" "${DIR}/*.pyo")
if(PY_BYTECODE)
    file(REMOVE ${PY_BYTECODE})
endif()
