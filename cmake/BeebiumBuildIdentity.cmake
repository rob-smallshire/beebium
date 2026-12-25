# Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
#
# This file is part of Beebium.
#
# Beebium is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. Beebium is distributed in the hope that it will
# be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
# You should have received a copy of the GNU General Public License along with Beebium.
# If not, see <https://www.gnu.org/licenses/>.

# Which build of the code this is (#334): the abbreviated git commit, with
# -dirty when tracked files had uncommitted changes, and the date.
#
#   beebium_add_build_identity(<target> <header filepath>)
#
# has every build of <target> first write a header, outside the source tree,
# defining BEEBIUM_BUILD_ID, e.g. "d0f1d9bf, 2026-12-05". The header is touched
# only when the identity has changed, so a build of the same commit on the same
# day recompiles nothing. Include it from one small source file, not from a
# header, so that little is recompiled when it does change.
#
# The commit is "unknown" outside a git checkout, such as a source tarball, or
# where git is missing. A build that knows its commit though it has no .git
# directory, as the Linux bundle's container does, passes BEEBIUM_BUILD_COMMIT.
#
# The file is also the script the build runs, by `cmake -P`.

get_filename_component(BEEBIUM_BUILD_IDENTITY_REPO_DIRPATH "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(BEEBIUM_BUILD_IDENTITY_SCRIPT_FILEPATH "${CMAKE_CURRENT_LIST_FILE}")

function(beebium_add_build_identity target header_filepath)
    set(BEEBIUM_BUILD_COMMIT "" CACHE STRING "The commit this build is of; empty to ask git")
    find_program(BEEBIUM_GIT_EXECUTABLE git)
    mark_as_advanced(BEEBIUM_GIT_EXECUTABLE)
    set(git "")
    if(BEEBIUM_GIT_EXECUTABLE)
        set(git "${BEEBIUM_GIT_EXECUTABLE}")
    endif()
    add_custom_target(${target}_header
        COMMAND ${CMAKE_COMMAND}
            "-DHEADER_FILEPATH=${header_filepath}"
            "-DCOMMIT=${BEEBIUM_BUILD_COMMIT}"
            "-DGIT=${git}"
            -P "${BEEBIUM_BUILD_IDENTITY_SCRIPT_FILEPATH}"
        BYPRODUCTS "${header_filepath}"
        COMMENT "Checking which build this is"
        VERBATIM
    )
    add_dependencies(${target} ${target}_header)
endfunction()

# Set `out_variable` to the commit the checkout is of, or to nothing.
function(beebium_git_commit git out_variable)
    set(${out_variable} "" PARENT_SCOPE)
    # safe.directory: a CI container's user may not own the checkout.
    # --no-optional-locks: a build must not hold the index lock against
    # someone committing in the same checkout. `git describe --dirty` would,
    # hence the separate status.
    set(run_git "${git}" --no-optional-locks
        -c "safe.directory=${BEEBIUM_BUILD_IDENTITY_REPO_DIRPATH}"
        -C "${BEEBIUM_BUILD_IDENTITY_REPO_DIRPATH}")
    # --exclude keeps tags out of it: the version already says those.
    execute_process(
        COMMAND ${run_git} describe --always --abbrev=8 "--exclude=*"
        OUTPUT_VARIABLE commit
        RESULT_VARIABLE result
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(NOT result EQUAL 0)
        return()
    endif()
    execute_process(
        COMMAND ${run_git} status --porcelain --untracked-files=no
        OUTPUT_VARIABLE changes
        ERROR_QUIET
    )
    if(changes)
        string(APPEND commit "-dirty")
    endif()
    set(${out_variable} "${commit}" PARENT_SCOPE)
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    # Only this tree's own .git: a tarball unpacked inside some other checkout
    # is not of that checkout's commit.
    if(NOT COMMIT AND GIT AND EXISTS "${BEEBIUM_BUILD_IDENTITY_REPO_DIRPATH}/.git")
        beebium_git_commit("${GIT}" COMMIT)
    endif()
    if(NOT COMMIT)
        set(COMMIT "unknown")
    endif()
    string(TIMESTAMP date "%Y-%m-%d" UTC)
    set(content "#pragma once\n#define BEEBIUM_BUILD_ID \"${COMMIT}, ${date}\"\n")
    set(existing "")
    if(EXISTS "${HEADER_FILEPATH}")
        file(READ "${HEADER_FILEPATH}" existing)
    endif()
    if(NOT existing STREQUAL content)
        file(WRITE "${HEADER_FILEPATH}" "${content}")
        message(STATUS "This build is ${COMMIT}, ${date}")
    endif()
endif()
