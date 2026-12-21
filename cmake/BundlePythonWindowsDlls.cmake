# Run with cmake -P, Windows only. Copies the DLLs Python needs from the Python installation:
# - the dependencies of the Python DLL go next to the executable, that is where the Python DLL is
#   and where Windows looks first,
# - the dependencies of the lib-dynload modules go into lib-dynload. Since Python 3.8 Windows looks
#   in the module's own folder for them but not in PATH, and keeping them there instead of next to
#   the executable means they are not picked up by anything else that loads a DLL of the same name.
# A DLL already next to the executable is not copied again: Python loads modules with
# LOAD_LIBRARY_SEARCH_DEFAULT_DIRS, which searches the executable's folder too.
# Windows' own DLLs are not copied.
# Inputs: OBJDUMP, PYTHON_DLL, DYNLOAD_DIR, EXE_DIR

#newer cmake normalizes the resolved paths itself, older ones need copy_dlls to do it
if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
endif()

set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM "windows+pe")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL "objdump")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${OBJDUMP}")

get_filename_component(PY_DLL_DIR "${PYTHON_DLL}" DIRECTORY)
file(TO_CMAKE_PATH "$ENV{SystemRoot}/System32" PY_SYSTEM_DIR)
#api sets are not files on disk, the loader maps them to system DLLs
set(PY_PRE_EXCLUDES "^api-ms-.*" "^ext-ms-.*")

#copies the resolved DLLs into DEST, except Windows' own, the ones already in DEST (the python.org
#layout ships them in DLLs/ next to the modules) and, if SKIP_DIR is given, the ones already there
function(copy_dlls DEST SKIP_DIR)
    string(TOLOWER "${PY_SYSTEM_DIR}" PY_SYSTEM_DIR_LOWER)
    string(TOLOWER "${DEST}" PY_DEST_LOWER)
    foreach(PY_DLL_RESOLVED ${ARGN})
        #the ones found through PATH come back with backslashes (C:\WINDOWS\system32/advapi32.dll)
        file(TO_CMAKE_PATH "${PY_DLL_RESOLVED}" PY_DLL)
        string(TOLOWER "${PY_DLL}" PY_DLL_LOWER)
        get_filename_component(PY_DLL_NAME "${PY_DLL}" NAME)
        get_filename_component(PY_DLL_DIR_LOWER "${PY_DLL_LOWER}" DIRECTORY)
        if(PY_DLL_LOWER MATCHES "^${PY_SYSTEM_DIR_LOWER}/" OR PY_DLL_DIR_LOWER STREQUAL PY_DEST_LOWER)
            continue()
        endif()
        if(SKIP_DIR AND EXISTS "${SKIP_DIR}/${PY_DLL_NAME}")
            continue()
        endif()
        file(COPY_FILE "${PY_DLL}" "${DEST}/${PY_DLL_NAME}" ONLY_IF_DIFFERENT)
    endforeach()
endfunction()

file(GET_RUNTIME_DEPENDENCIES
        LIBRARIES "${PYTHON_DLL}"
        DIRECTORIES "${PY_DLL_DIR}" "${PY_SYSTEM_DIR}"
        PRE_EXCLUDE_REGEXES ${PY_PRE_EXCLUDES}
        RESOLVED_DEPENDENCIES_VAR PY_DLL_DEPENDENCIES
        UNRESOLVED_DEPENDENCIES_VAR PY_DLL_UNRESOLVED)
if(PY_DLL_UNRESOLVED)
    message(WARNING "Python DLL dependencies not found, Python may not start on other machines: ${PY_DLL_UNRESOLVED}")
endif()
copy_dlls("${EXE_DIR}" "" ${PY_DLL_DEPENDENCIES})

file(GLOB PY_MODULES "${DYNLOAD_DIR}/*.pyd")
file(GET_RUNTIME_DEPENDENCIES
        MODULES ${PY_MODULES}
        DIRECTORIES "${DYNLOAD_DIR}" "${PY_DLL_DIR}" "${PY_SYSTEM_DIR}"
        PRE_EXCLUDE_REGEXES ${PY_PRE_EXCLUDES}
        RESOLVED_DEPENDENCIES_VAR PY_MODULE_DEPENDENCIES
        UNRESOLVED_DEPENDENCIES_VAR PY_MODULE_UNRESOLVED)
if(PY_MODULE_UNRESOLVED)
    message(WARNING "Python module dependencies not found, those modules will fail to import: ${PY_MODULE_UNRESOLVED}")
endif()
copy_dlls("${DYNLOAD_DIR}" "${EXE_DIR}" ${PY_MODULE_DEPENDENCIES})
