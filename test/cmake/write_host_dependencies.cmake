# SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
# SPDX-License-Identifier: GPL-3.0-or-later

# Record the target graph as well as runtime libraries: static archives and
# --as-needed can otherwise hide a forbidden dependency from ldd. Conservatively
# inspect every conditional branch of link expressions, including LINK_ONLY.
function(write_host_dependencies root output)
    set(pending "${root}")
    set(visited)
    set(manifest)
    while(pending)
        list(POP_FRONT pending target)
        if(target IN_LIST visited)
            continue()
        endif()
        list(APPEND visited "${target}")
        string(APPEND manifest "${target}\n")
        foreach(property IN ITEMS LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
            get_target_property(links "${target}" "${property}")
            if(NOT links)
                continue()
            endif()
            string(APPEND manifest "${links}\n")
            string(REGEX MATCHALL "[A-Za-z_][A-Za-z0-9_.:+-]*" candidates "${links}")
            foreach(candidate IN LISTS candidates)
                if(TARGET "${candidate}")
                    list(APPEND pending "${candidate}")
                endif()
            endforeach()
        endforeach()
    endwhile()
    file(WRITE "${output}" "${manifest}")
endfunction()
