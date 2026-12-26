# cmake -P test_msl_bindings.cmake: the slots of a Metal shader are the ones SDL GPU binds to
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/MgeMslBindings.cmake")

function(check name input expected)
    set(text "${input}")
    mge_msl_bindings(text)
    if(NOT text STREQUAL expected)
        message(SEND_ERROR "${name}:\n  ${text}\ninstead of\n  ${expected}")
    endif()
endfunction()

# The entry point as spirv-cross writes it, with the parameters in the order of their first use. The
# uniforms are of set 3 and the rest of set 2, so numbers repeat; the storage buffers follow three samplers
check("fragment"
    "struct A { float x[2]; };\nfragment out main0(in i [[stage_in]], constant Shadows& _1 [[buffer(2)]], constant Lighting& _2 [[buffer(0)]], const device Clusters& _3 [[buffer(10)]], constant Lights& _4 [[buffer(1)]], const device List& _5 [[buffer(9)]], depth2d_array<float> shadow [[texture(1)]], texture2d<float> normals [[texture(2)]], texture2d<float> albedo [[texture(0)]], sampler shadowSmplr [[sampler(1)]], sampler normalsSmplr [[sampler(2)]], sampler albedoSmplr [[sampler(0)]], float4 p [[position]])\n{"
    "struct A { float x[2]; };\nfragment out main0(in i [[stage_in]], constant Shadows& _1 [[buffer(2)]], constant Lighting& _2 [[buffer(0)]], const device Clusters& _3 [[buffer(4)]], constant Lights& _4 [[buffer(1)]], const device List& _5 [[buffer(3)]], depth2d_array<float> shadow [[texture(1)]], texture2d<float> normals [[texture(2)]], texture2d<float> albedo [[texture(0)]], sampler shadowSmplr [[sampler(1)]], sampler normalsSmplr [[sampler(2)]], sampler albedoSmplr [[sampler(0)]], float4 p [[position]])\n{")

check("vertex"
    "vertex out main0(in i [[stage_in]], const device Joints& _1 [[buffer(0)]], constant Transforms& _2 [[buffer(0)]], const device Instances& _3 [[buffer(1)]], uint id [[instance_id]])"
    "vertex out main0(in i [[stage_in]], const device Joints& _1 [[buffer(1)]], constant Transforms& _2 [[buffer(0)]], const device Instances& _3 [[buffer(2)]], uint id [[instance_id]])")

check("compute"
    "kernel void main0(device Out& _1 [[buffer(1)]], constant Params& _2 [[buffer(0)]], device Args& _3 [[buffer(0)]], const device In& _4 [[buffer(11)]], const device First& _5 [[buffer(2)]], texture2d<float, access::write> image [[texture(0)]], texture2d<uint, access::read> source [[texture(1)]], texturecube<float> sky [[texture(0)]], sampler skySmplr [[sampler(0)]], uint3 id [[thread_position_in_grid]])"
    "kernel void main0(device Out& _1 [[buffer(4)]], constant Params& _2 [[buffer(0)]], device Args& _3 [[buffer(3)]], const device In& _4 [[buffer(2)]], const device First& _5 [[buffer(1)]], texture2d<float, access::write> image [[texture(2)]], texture2d<uint, access::read> source [[texture(1)]], texturecube<float> sky [[texture(0)]], sampler skySmplr [[sampler(0)]], uint3 id [[thread_position_in_grid]])")

check("nothing to bind" "vertex out main0(uint id [[vertex_id]])" "vertex out main0(uint id [[vertex_id]])")
