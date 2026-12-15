# Build and packaging entry points need the headers before configuring or archiving.
cmake_minimum_required(VERSION 3.21)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(header "${root}/thirdparty/openfx/include/ofxCore.h")
if(EXISTS "${header}")
    return()
endif()

# Leave populated checkouts alone, including developers' local changes.
if(EXISTS "${root}/.git" AND NOT EXISTS "${root}/thirdparty/openfx/.git")
    find_program(git_program git)
    if(git_program)
        message(STATUS "Initializing the OpenFX submodule")
        execute_process(COMMAND "${git_program}" submodule update --init -- thirdparty/openfx
                        WORKING_DIRECTORY "${root}" COMMAND_ERROR_IS_FATAL ANY)
    endif()
endif()
if(NOT EXISTS "${header}")
    message(FATAL_ERROR "Missing ${header}. In a Git checkout, run "
                        "'git submodule update --init thirdparty/openfx' from the repository root. "
                        "For a source archive, provide thirdparty/openfx/include before building.")
endif()
