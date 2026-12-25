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
#   beebium_write_build_identity(<header filepath>)
#
# writes a header defining BEEBIUM_BUILD_ID, e.g. "d0f1d9bf, 2026-12-05". It
# runs at configure time, so an incremental build keeps the identity of its last
# configure. The file is touched only when the identity changes. Include it from
# one small source file, not from a header, so that little is recompiled.
#
# The commit is "unknown" outside a git checkout, such as a source tarball, or
# where git is missing. A build that knows its commit though it has no .git
# directory, as the Linux bundle's container does, passes BEEBIUM_BUILD_COMMIT.

set(BEEBIUM_BUILD_COMMIT "" CACHE STRING
    "The commit this build is of; empty to ask git")

get_filename_component(BEEBIUM_BUILD_IDENTITY_REPO_DIRPATH "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

function(beebium_write_build_identity header_filepath)
    set(commit "${BEEBIUM_BUILD_COMMIT}")
    # Only this tree's own .git: a tarball unpacked inside some other checkout
    # is not of that checkout's commit.
    if(NOT commit AND EXISTS "${BEEBIUM_BUILD_IDENTITY_REPO_DIRPATH}/.git")
        find_program(BEEBIUM_GIT_EXECUTABLE git)
        mark_as_advanced(BEEBIUM_GIT_EXECUTABLE)
        if(BEEBIUM_GIT_EXECUTABLE)
            # --exclude keeps tags out of it: the version already says those.
            # safe.directory: a CI container's user may not own the checkout.
            execute_process(
                COMMAND "${BEEBIUM_GIT_EXECUTABLE}"
                    -c "safe.directory=${BEEBIUM_BUILD_IDENTITY_REPO_DIRPATH}"
                    describe --always --dirty --abbrev=8 "--exclude=*"
                WORKING_DIRECTORY "${BEEBIUM_BUILD_IDENTITY_REPO_DIRPATH}"
                OUTPUT_VARIABLE commit
                RESULT_VARIABLE result
                OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET
            )
            if(NOT result EQUAL 0)
                set(commit "")
            endif()
        endif()
    endif()
    if(NOT commit)
        set(commit "unknown")
    endif()
    string(TIMESTAMP date "%Y-%m-%d" UTC)
    set(content "#pragma once\n#define BEEBIUM_BUILD_ID \"${commit}, ${date}\"\n")
    set(existing "")
    if(EXISTS "${header_filepath}")
        file(READ "${header_filepath}" existing)
    endif()
    if(NOT existing STREQUAL content)
        file(WRITE "${header_filepath}" "${content}")
    endif()
    message(STATUS "Beebium build identity: ${commit}, ${date}")
endfunction()
