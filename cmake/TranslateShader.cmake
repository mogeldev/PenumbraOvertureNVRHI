# Turns one of the GLSL 1.20 stages in core/programs into Vulkan GLSL.
#
#   cmake -DINPUT=<file> -DOUTPUT=<file> -P TranslateShader.cmake
#
# The stages follow a fixed pattern (see core/programs), so this only has to
# replace the OpenGL built-ins, collect the uniforms in a block and split the
# samplers. The number at the end of a sampler name is its texture unit.

file(READ "${INPUT}" _source)
get_filename_component(_ext "${INPUT}" EXT)

# Git may have checked out the file with Windows line ends.
string(REPLACE "\r" "" _source "${_source}")

string(REGEX REPLACE "#version[^\n]*\n" "" _source "${_source}")
string(REGEX REPLACE "#extension[^\n]*\n" "" _source "${_source}")

set(_uniforms "")
set(_samplers "")
string(REGEX MATCHALL "uniform[ \t]+[A-Za-z0-9]+[ \t]+[A-Za-z0-9_]+" _declarations "${_source}")
foreach(_declaration IN LISTS _declarations)
    string(REGEX MATCH "uniform[ \t]+([A-Za-z0-9]+)[ \t]+([A-Za-z0-9_]+)" _unused "${_declaration}")
    set(_type "${CMAKE_MATCH_1}")
    set(_name "${CMAKE_MATCH_2}")
    if(_type MATCHES "^sampler")
        if(NOT _name MATCHES "([0-9]+)$")
            message(FATAL_ERROR "${INPUT}: sampler '${_name}' has no texture unit at the end of its name")
        endif()
        set(_unit "${CMAKE_MATCH_1}")
        math(EXPR _sampler_binding "128 + ${_unit}")
        # The prefix tells the backend which OpenGL texture target is meant.
        if(_type STREQUAL "samplerCube")
            math(EXPR _binding "8 + ${_unit}")
            set(_prefix "hplTexCube")
            set(_texture_type "textureCube")
            set(_combined "samplerCube")
        else()
            set(_binding "${_unit}")
            set(_texture_type "texture2D")
            set(_combined "sampler2D")
            if(_type STREQUAL "sampler1D")
                set(_prefix "hplTex1D")
            elseif(_type STREQUAL "sampler2D")
                set(_prefix "hplTex2D")
            elseif(_type STREQUAL "sampler2DRect")
                set(_prefix "hplTexRect")
            else()
                message(FATAL_ERROR "${INPUT}: sampler type '${_type}' is not supported")
            endif()
        endif()
        string(APPEND _samplers
            "layout(set = 0, binding = ${_binding}) uniform ${_texture_type} ${_prefix}_${_name};\n"
            "layout(set = 0, binding = ${_sampler_binding}) uniform sampler hplSampler${_unit};\n"
            "#define ${_name} ${_combined}(${_prefix}_${_name}, hplSampler${_unit})\n")
    else()
        string(APPEND _uniforms "\t${_type} ${_name};\n")
    endif()
endforeach()
string(REGEX REPLACE "uniform[ \t]+[A-Za-z0-9]+[ \t]+[A-Za-z0-9_]+[ \t]*;[ \t]*\n" "" _source "${_source}")

set(_header "#version 450\n#extension GL_GOOGLE_include_directive : enable\n")

if(_ext MATCHES "\\.vert$")
    string(APPEND _header "#include \"VertexCommon.glsl\"\n")
    set(_uniform_binding 256)
    # The varyings are the outputs in VertexCommon.glsl.
    string(REGEX REPLACE "varying[ \t]+vec4[ \t]+[A-Za-z0-9_]+[ \t]*;[ \t]*\n" "" _source "${_source}")
    foreach(_builtin IN ITEMS Vertex Normal Color FrontColor
            MultiTexCoord0 MultiTexCoord1 MultiTexCoord2 MultiTexCoord3)
        string(REGEX REPLACE "gl_${_builtin}([^A-Za-z0-9])" "hpl${_builtin}\\1" _source "${_source}")
    endforeach()
    string(REPLACE "gl_TexCoord[" "hplFixedTexCoord[" _source "${_source}")
    set(_finish "hplFinishVertex")
else()
    string(APPEND _header "#include \"FragmentCommon.glsl\"\n")
    set(_uniform_binding 257)
    set(_location 0)
    foreach(_varying IN ITEMS hplColor0 hplTex0 hplTex1 hplTexCoord0 hplTexCoord1 hplTexCoord2 hplTexCoord3)
        string(REGEX REPLACE "varying[ \t]+vec4[ \t]+${_varying}[ \t]*;"
            "layout(location = ${_location}) in vec4 ${_varying};" _source "${_source}")
        math(EXPR _location "${_location} + 1")
    endforeach()
    string(REPLACE "gl_FragColor" "hplFragColor" _source "${_source}")
    foreach(_function IN ITEMS texture1D texture2DRect texture2DProj texture2D textureCube)
        string(SUBSTRING "${_function}" 7 -1 _suffix)
        string(REGEX REPLACE "([^A-Za-z0-9_])${_function}\\(" "\\1hplTexture${_suffix}(" _source "${_source}")
    endforeach()
    set(_finish "hplFinishFragment")
endif()

if(_source MATCHES "varying|gl_(Vertex|Normal|Color|FrontColor|MultiTexCoord|TexCoord|FragColor)")
    message(FATAL_ERROR "${INPUT}: '${CMAKE_MATCH_0}' is not supported by TranslateShader.cmake")
endif()

if(_uniforms)
    string(APPEND _header
        "layout(std140, set = 0, binding = ${_uniform_binding}) uniform hplUniforms\n{\n${_uniforms}};\n")
endif()

file(WRITE "${OUTPUT}"
    "${_header}${_samplers}#define main hplMain\n${_source}\n#undef main\nvoid main()\n{\n\thplMain();\n\t${_finish}();\n}\n")
