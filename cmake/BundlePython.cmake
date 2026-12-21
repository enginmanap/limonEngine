#Finds Python and creates a minimal python environment for embedding.
#Only implemented for MinGW, needs testing for linux, we don't support visual studio anyway

function(find_python_environment)
    find_package(Python3 COMPONENTS Interpreter Development REQUIRED)

    # Get the source of the standard library (e.g., /mingw64/lib/python3.1)
    execute_process(
            COMMAND "${Python3_EXECUTABLE}" -c "import sysconfig; print(sysconfig.get_path('stdlib'), end='')"
            OUTPUT_VARIABLE PY_SRC_STDLIB
    )

    # Extract version name (python3.12)
    get_filename_component(PY_VER_NAME "${PY_SRC_STDLIB}" NAME)

    set(PY_TEMP_DIR "${CMAKE_BINARY_DIR}/python_temp_build" CACHE INTERNAL "Temporary directory for Python bundling")
    set(PY_DIST_DIR "${CMAKE_BINARY_DIR}/Python" CACHE INTERNAL "Output directory for Python distribution")
    set(PY_DIST_LIB "${PY_DIST_DIR}/lib/${PY_VER_NAME}" CACHE INTERNAL "Python library directory")
    set(PY_SRC_STDLIB "${PY_SRC_STDLIB}" CACHE INTERNAL "Python library source directory")
    set(PY_EXECUTABLE "${Python3_EXECUTABLE}" CACHE INTERNAL "Python that compiles the bundled library, the same version as the embedded one")

    # Set the bundle zip path if not already defined
    if(NOT DEFINED PYTHON_BUNDLE_ZIP)
        set(PYTHON_BUNDLE_ZIP "${PY_DIST_LIB}/site-packages.zip" CACHE INTERNAL "Path to the bundled Python site-packages.zip" FORCE)
    else()
        # Ensure the directory exists
        get_filename_component(PYTHON_BUNDLE_DIR "${PYTHON_BUNDLE_ZIP}" DIRECTORY)
        file(MAKE_DIRECTORY "${PYTHON_BUNDLE_DIR}")
        set(PYTHON_BUNDLE_ZIP "${PYTHON_BUNDLE_ZIP}" CACHE INTERNAL "Path to the bundled Python site-packages.zip" FORCE)
    endif()

    # Set variables in parent scope
    set(PY_VER_NAME "${PY_VER_NAME}" PARENT_SCOPE)
    set(PYTHON_BUNDLE_ZIP "${PYTHON_BUNDLE_ZIP}" PARENT_SCOPE)
    set(PY_TEMP_DIR "${PY_TEMP_DIR}" PARENT_SCOPE)
    set(PY_DIST_DIR "${PY_DIST_DIR}" PARENT_SCOPE)
    set(PY_DIST_LIB "${PY_DIST_LIB}" PARENT_SCOPE)
endfunction()

function(bundle_python_environment TARGET_NAME)
    add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
            COMMENT "Bundling Minimal Python Environment... PY_VER_NAME: ${PY_VER_NAME}, PYTHON_BUNDLE_ZIP: ${PYTHON_BUNDLE_ZIP}, PY_TEMP_DIR: ${PY_TEMP_DIR}, PY_DIST_DIR: ${PY_DIST_DIR}, PY_DIST_LIB: ${PY_DIST_LIB}, PY_SRC_STDLIB: ${PY_SRC_STDLIB}"

            # A. Cleanup previous build
            COMMAND ${CMAKE_COMMAND} -E remove_directory "${PY_TEMP_DIR}"
            COMMAND ${CMAKE_COMMAND} -E remove_directory "${PY_DIST_DIR}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${PY_TEMP_DIR}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${PY_DIST_LIB}"

            # B. Copy FULL Standard Lib to Temp
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${PY_SRC_STDLIB}" "${PY_TEMP_DIR}"
    )

    #the list of what is removed is in the script
    add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
            COMMENT "Removing what the embedded Python doesn't need..."
            COMMAND ${CMAKE_COMMAND} -DDIR=${PY_TEMP_DIR} -P "${CMAKE_SOURCE_DIR}/cmake/BundlePythonExclude.cmake"
            VERBATIM
    )

    # zipimport never writes bytecode, so a sources-only zip is compiled again by every interpreter, every world load.
    # -b: zipimport only finds a .pyc next to its .py, never in __pycache__. Must run after the exclusions, the test
    # folders hold files with syntax errors on purpose
    add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
            COMMENT "Compiling Python..."
            COMMAND "${PY_EXECUTABLE}" -m compileall -b -q -j 0 --invalidation-mode unchecked-hash "${PY_TEMP_DIR}"
            VERBATIM
    )

    # Unix-style Python installs (e.g. MSYS2) put binary extension modules inside the stdlib
    # tree at lib-dynload/, which ends up copied into PY_TEMP_DIR and needs to be moved out.
    # Windows-installer-style Python (e.g. python.org) instead keeps them in a DLLs/ folder
    # that is a sibling of Lib/, so there is nothing under PY_TEMP_DIR to rename in that case.
    if(EXISTS "${PY_SRC_STDLIB}/lib-dynload")
        add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
                COMMENT "Compressing Python..."

                # 1. Move Binary Extensions (lib-dynload) OUT of the temp folder
                # (Python cannot load DLLs from inside a zip)
                COMMAND ${CMAKE_COMMAND} -E rename
                "${PY_TEMP_DIR}/lib-dynload"
                "${PY_DIST_LIB}/lib-dynload"

                # 2. Zip the remaining .py files
                COMMAND ${CMAKE_COMMAND} -E chdir "${PY_TEMP_DIR}"
                ${CMAKE_COMMAND} -E tar "cf" "${PYTHON_BUNDLE_ZIP}" --format=zip .

                # 3. Cleanup Temp
                COMMAND ${CMAKE_COMMAND} -E remove_directory "${PY_TEMP_DIR}"
        )
    else()
        get_filename_component(PY_INSTALL_DIR "${PY_SRC_STDLIB}" DIRECTORY)

        add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
                COMMENT "Compressing Python..."

                # 1. Copy Binary Extensions from the sibling DLLs folder
                # (Python cannot load DLLs from inside a zip)
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${PY_INSTALL_DIR}/DLLs"
                "${PY_DIST_LIB}/lib-dynload"

                # 2. Zip the remaining .py files
                COMMAND ${CMAKE_COMMAND} -E chdir "${PY_TEMP_DIR}"
                ${CMAKE_COMMAND} -E tar "cf" "${PYTHON_BUNDLE_ZIP}" --format=zip .

                # 3. Cleanup Temp
                COMMAND ${CMAKE_COMMAND} -E remove_directory "${PY_TEMP_DIR}"
        )
    endif()

    # 4. HANDLE MAIN DLL (Windows/MinGW Specific)
    if(WIN32)
        get_filename_component(PY_LIB_PARENT "${PY_SRC_STDLIB}" DIRECTORY)

        if(EXISTS "${PY_SRC_STDLIB}/lib-dynload")
            # MSYS2 layout: Lib/ is "<root>/lib/python3.Y", and the DLL lives in "<root>/bin".
            get_filename_component(PY_ROOT "${PY_LIB_PARENT}" DIRECTORY)
            set(MSYS_DLL "${PY_ROOT}/bin/libpython${Python3_VERSION_MAJOR}.${Python3_VERSION_MINOR}.dll")
        else()
            # Windows-installer (python.org) layout: Lib/ is "<root>/Lib", and the versioned
            # DLL (e.g. python314.dll) sits directly in "<root>", not in a bin/ subfolder.
            set(MSYS_DLL "${PY_LIB_PARENT}/python${Python3_VERSION_MAJOR}${Python3_VERSION_MINOR}.dll")
        endif()

        add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
                COMMENT "Copying Python DLL..."
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${MSYS_DLL}"
                "$<TARGET_FILE_DIR:${TARGET_NAME}>/"
        )

        # The DLLs the Python DLL and the modules need (MSYS2 keeps them in its bin folder, not
        # with the modules), otherwise ssl, ctypes, lzma etc. fail on a machine without MSYS2
        if(CMAKE_OBJDUMP)
            add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
                    COMMENT "Copying the DLLs Python needs..."
                    COMMAND ${CMAKE_COMMAND} -DOBJDUMP=${CMAKE_OBJDUMP} -DPYTHON_DLL=${MSYS_DLL}
                            -DDYNLOAD_DIR=${PY_DIST_LIB}/lib-dynload -DEXE_DIR=$<TARGET_FILE_DIR:${TARGET_NAME}>
                            -P "${CMAKE_SOURCE_DIR}/cmake/BundlePythonWindowsDlls.cmake"
                    VERBATIM
            )
        else()
            message(WARNING "objdump not found, the DLLs Python needs are not bundled")
        endif()
    elseif(APPLE)
        # The libraries the modules need (Homebrew's openssl, xz etc.), otherwise those modules fail
        # on a machine without Homebrew
        find_program(DYLIBBUNDLER_EXECUTABLE dylibbundler)
        find_program(CODESIGN_EXECUTABLE codesign)
        if(DYLIBBUNDLER_EXECUTABLE AND CODESIGN_EXECUTABLE)
            add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
                    COMMENT "Copying the libraries the Python modules need..."
                    COMMAND ${CMAKE_COMMAND} -DDYLIBBUNDLER=${DYLIBBUNDLER_EXECUTABLE} -DCODESIGN=${CODESIGN_EXECUTABLE}
                            -DDYNLOAD_DIR=${PY_DIST_LIB}/lib-dynload
                            -P "${CMAKE_SOURCE_DIR}/cmake/BundlePythonMacDylibs.cmake"
                    VERBATIM
            )
        else()
            message(WARNING "dylibbundler or codesign not found, the libraries the Python modules need are not bundled. Run 'brew install dylibbundler'")
        endif()
    endif()

endfunction()