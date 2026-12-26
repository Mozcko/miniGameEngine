# mge_msl_bindings(<variable with MSL text>): the resource slots SDL GPU gives to a Metal shader.
#
# The text comes from spirv-cross --msl-decoration-binding, where [[buffer(N)]], [[texture(N)]] and
# [[sampler(N)]] are the GLSL bindings. Those restart in each set, and SDL counts through all of them:
#   buffers:  uniforms, read-only storage, read-write storage
#   textures: sampled, read-only storage, read-write storage (samplers have the index of their texture)
# each kind by its GLSL binding. A resource that the shader declares but never uses must be the last of its
# kind: spirv-cross leaves it out and the next ones would move up.
function(_mge_msl_renumber text_var kind)
    set(text "${${text_var}}")
    set(next 0)
    foreach(pattern IN LISTS ARGN)
        # By binding: "0007<parameter>" sorts as text
        string(REGEX MATCHALL "${pattern}[^,;()]*\\[\\[${kind}\\([0-9]+\\)\\]\\]" parameters "${text}")
        set(sorted "")
        foreach(parameter IN LISTS parameters)
            string(REGEX REPLACE ".*\\[\\[${kind}\\(([0-9]+)\\)\\]\\]$" "\\1" binding "${parameter}")
            math(EXPR key "10000 + ${binding}")
            list(APPEND sorted "${key}${parameter}")
        endforeach()
        list(SORT sorted)
        foreach(entry IN LISTS sorted)
            string(SUBSTRING "${entry}" 5 -1 parameter)
            string(REGEX REPLACE "\\[\\[${kind}\\([0-9]+\\)\\]\\]$" "[[${kind}<${next}>]]" numbered "${parameter}")
            string(REPLACE "${parameter}" "${numbered}" text "${text}")
            math(EXPR next "${next} + 1")
        endforeach()
    endforeach()
    string(REGEX REPLACE "\\[\\[${kind}<([0-9]+)>\\]\\]" "[[${kind}(\\1)]]" text "${text}")
    set(${text_var} "${text}" PARENT_SCOPE)
endfunction()

function(mge_msl_bindings text_var)
    set(text "${${text_var}}")
    _mge_msl_renumber(text buffer "[(,] *constant " "[(,] *const device " "[(,] *device ")
    # Commas inside of <> are part of the type
    set(plain "[(,] *(texture|depth)[a-z0-9_]*<[a-z0-9]+(, access::sample)?> ")
    _mge_msl_renumber(text texture "${plain}" "[(,] *texture[a-z0-9_]*<[a-z0-9]+, access::read> "
                      "[(,] *texture[a-z0-9_]*<[a-z0-9]+, access::(write|read_write)> ")
    set(${text_var} "${text}" PARENT_SCOPE)
endfunction()
