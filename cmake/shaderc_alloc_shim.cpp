/*
 * Lightweight allocator symbol definition for HLSL-only mx_shaderc build
 * (when SHADERC_CONFIG_HAS_GLSLANG == 0, shaderc_spirv.cpp omits g_allocator).
 */
#include <bx/allocator.h>

namespace bgfx
{
    static bx::DefaultAllocator s_mxShadercAllocator;
    bx::AllocatorI* g_allocator = &s_mxShadercAllocator;
}
