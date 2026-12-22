# ==============================================================================
# BgfxSdk.cmake — Zero-blackbox CMake integration for bx + bimg + bgfx + shaderc
# Windows primary backend: Direct3D 11 (hardware + WARP fallback)
# ==============================================================================

set(_MX_DEFAULT_BGFX_DIR "${CMAKE_SOURCE_DIR}/.local/sdk/bgfx_sdk")
if(DEFINED ENV{MX_BGFX_SDK_DIR} AND EXISTS "$ENV{MX_BGFX_SDK_DIR}/bx/src/amalgamated.cpp")
    set(_MX_DEFAULT_BGFX_DIR "$ENV{MX_BGFX_SDK_DIR}")
elseif(NOT EXISTS "${_MX_DEFAULT_BGFX_DIR}/bx/src/amalgamated.cpp")
    if(EXISTS "${CMAKE_SOURCE_DIR}/.local/bgfx_sdk/bx/src/amalgamated.cpp")
        set(_MX_DEFAULT_BGFX_DIR "${CMAKE_SOURCE_DIR}/.local/bgfx_sdk")
    elseif(EXISTS "${CMAKE_SOURCE_DIR}/third_party/bgfx_sdk/bx/src/amalgamated.cpp")
        set(_MX_DEFAULT_BGFX_DIR "${CMAKE_SOURCE_DIR}/third_party/bgfx_sdk")
    endif()
endif()
set(MX_BGFX_SDK_DIR "${_MX_DEFAULT_BGFX_DIR}" CACHE PATH "Path to bx/bimg/bgfx sources")
set(BX_DIR   "${MX_BGFX_SDK_DIR}/bx")
set(BIMG_DIR "${MX_BGFX_SDK_DIR}/bimg")
set(BGFX_DIR "${MX_BGFX_SDK_DIR}/bgfx")

if(NOT EXISTS "${BX_DIR}/src/amalgamated.cpp" OR NOT EXISTS "${BGFX_DIR}/src/amalgamated.cpp")
    message(FATAL_ERROR "Missing bx/bimg/bgfx sources under ${MX_BGFX_SDK_DIR}. Run build.cmd or powershell -File tools/setup_sdk.ps1 -FetchBgfx")
endif()

if(WIN32)
    include("${CMAKE_CURRENT_LIST_DIR}/PatchBgfxWin7Compat.cmake")
    mx_ensure_bgfx_win7_compat("${BX_DIR}" "${BGFX_DIR}")
endif()

set(MX_BGFX_COMMON_DEFS
    __STDC_LIMIT_MACROS
    __STDC_FORMAT_MACROS
    __STDC_CONSTANT_MACROS
    NOMINMAX
    BX_CONFIG_DEBUG=0
)

# ------------------------------------------------------------------------------
# 1. bx (amalgamated single-TU build)
# ------------------------------------------------------------------------------
add_library(bx STATIC "${BX_DIR}/src/amalgamated.cpp")
set_target_properties(bx PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(bx
    PUBLIC  "${BX_DIR}/include"
    PRIVATE "${BX_DIR}/3rdparty"
)
if(MSVC)
    target_include_directories(bx PUBLIC "${BX_DIR}/include/compat/msvc")
    target_compile_options(bx PUBLIC /Zc:__cplusplus /Zc:preprocessor /utf-8 /W0)
endif()
target_compile_definitions(bx PUBLIC ${MX_BGFX_COMMON_DEFS})

# ------------------------------------------------------------------------------
# 2. bimg (minimal core + WIC encoder + ASTC amalgamated)
# ------------------------------------------------------------------------------
add_library(bimg STATIC
    "${BIMG_DIR}/src/image.cpp"
    "${BIMG_DIR}/src/image_encode_wic.cpp"
    "${BIMG_DIR}/3rdparty/astc-encoder/astcenc-amalgamated.cpp"
    "${BIMG_DIR}/3rdparty/astc-encoder/source/astcenc_symbolic_physical.cpp"
)
set_target_properties(bimg PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(bimg
    PUBLIC  "${BIMG_DIR}/include"
    PRIVATE "${BIMG_DIR}/3rdparty/astc-encoder/include"
)
target_compile_definitions(bimg PRIVATE ASTCENC_F16C=0 ASTCENC_NEON=0)
target_link_libraries(bimg PUBLIC bx)
if(MSVC)
    target_compile_options(bimg PRIVATE /W0)
endif()

# ------------------------------------------------------------------------------
# 3. bgfx (amalgamated single-TU build, Direct3D 11 primary on Windows)
# ------------------------------------------------------------------------------
add_library(bgfx STATIC "${BGFX_DIR}/src/amalgamated.cpp")
set_target_properties(bgfx PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(bgfx
    PUBLIC  "${BGFX_DIR}/include"
    PRIVATE "${BGFX_DIR}/3rdparty"
            "${BGFX_DIR}/3rdparty/khronos"
)
if(WIN32)
    target_compile_definitions(bgfx
        PRIVATE
            BGFX_CONFIG_RENDERER_DIRECT3D11=1
            BGFX_CONFIG_RENDERER_DIRECT3D12=0
            BGFX_CONFIG_RENDERER_OPENGL=0
            BGFX_CONFIG_RENDERER_VULKAN=0
            BGFX_CONFIG_RENDERER_WEBGPU=0
            BGFX_CONFIG_MULTITHREADED=0
    )
    target_link_libraries(bgfx PUBLIC gdi32 psapi user32 ole32 uuid d3d11 dxgi)
else()
    # 国产 Linux 桌面 (银河麒麟 / 统信 UOS / 中科方德 / openEuler)：启用 OpenGL 3.3 Core 硬件驱动 + Mesa llvmpipe 软光栅双模渲染
    target_compile_definitions(bgfx
        PRIVATE
            BGFX_CONFIG_RENDERER_DIRECT3D11=0
            BGFX_CONFIG_RENDERER_DIRECT3D12=0
            BGFX_CONFIG_RENDERER_OPENGL=33
            BGFX_CONFIG_RENDERER_VULKAN=0
            BGFX_CONFIG_RENDERER_WEBGPU=0
            BGFX_CONFIG_MULTITHREADED=0
    )
    target_link_libraries(bgfx PUBLIC GL X11 dl pthread rt)
endif()
target_link_libraries(bgfx PUBLIC bx bimg)
if(MSVC)
    target_compile_options(bgfx PRIVATE /bigobj /W0)
else()
    target_compile_options(bgfx PRIVATE -w)
endif()

# Expose clean C/C++17-compatible public header target so Qt MOC / OCCT targets
# do not inherit C++20 /Zc:preprocessor flags unless they include bx headers.
add_library(bgfx_headers INTERFACE)
target_include_directories(bgfx_headers INTERFACE "${BGFX_DIR}/include")

# ------------------------------------------------------------------------------
# 4. mx_shaderc (native Windows D3DCompiler_47 HLSL -> embedded .bin.h compiler)
# ------------------------------------------------------------------------------
add_executable(mx_shaderc
    "${BGFX_DIR}/tools/shaderc/pp.cpp"
    "${BGFX_DIR}/tools/shaderc/shaderc.cpp"
    "${BGFX_DIR}/tools/shaderc/shaderc_hlsl.cpp"
    "${BGFX_DIR}/tools/shaderc/shaderc_dxil.cpp"
    "${BGFX_DIR}/tools/shaderc/shaderc_glsl.cpp"
    "${BGFX_DIR}/tools/shaderc/shaderc_metal.cpp"
    "${BGFX_DIR}/tools/shaderc/shaderc_pssl.cpp"
    "${BGFX_DIR}/tools/shaderc/shaderc_spirv.cpp"
    "${BGFX_DIR}/tools/shaderc/shaderc_wgsl.cpp"
    "${BGFX_DIR}/src/vertexlayout.cpp"
    "${BGFX_DIR}/src/shader.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/shaderc_alloc_shim.cpp"
)
set_target_properties(mx_shaderc PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(mx_shaderc PRIVATE
    "${BIMG_DIR}/include"
    "${BGFX_DIR}/include"
    "${BGFX_DIR}/src"
    "${BX_DIR}/3rdparty"
)
if(WIN32)
    target_compile_definitions(mx_shaderc PRIVATE
        SHADERC_CONFIG_HAS_D3DCOMPILER=1
        SHADERC_CONFIG_HAS_DXC=0
        SHADERC_CONFIG_HAS_GLSLANG=0
        SHADERC_CONFIG_HAS_TINT=0
    )
    target_link_libraries(mx_shaderc PRIVATE bx psapi d3dcompiler)
else()
    target_compile_definitions(mx_shaderc PRIVATE
        SHADERC_CONFIG_HAS_D3DCOMPILER=0
        SHADERC_CONFIG_HAS_DXC=0
        SHADERC_CONFIG_HAS_GLSLANG=0
        SHADERC_CONFIG_HAS_TINT=0
    )
    target_link_libraries(mx_shaderc PRIVATE bx dl pthread)
endif()
if(MSVC)
    target_compile_options(mx_shaderc PRIVATE /W0)
else()
    target_compile_options(mx_shaderc PRIVATE -w)
endif()

# ------------------------------------------------------------------------------
# Helper: compile bgfx .sc shader -> embedded C header (.bin.h)
# Windows: D3D11 SM 5.0; Domestic Linux: GLSL 150 (OpenGL 3.2+ Core / Mesa)
# ------------------------------------------------------------------------------
function(mx_compile_bgfx_shader)
    cmake_parse_arguments(SH "" "TYPE;INPUT;VARYING;ARRAY_NAME;OUTPUT" "" ${ARGN})
    get_filename_component(_out_dir "${SH_OUTPUT}" DIRECTORY)
    file(MAKE_DIRECTORY "${_out_dir}")
    if(WIN32)
        set(_platform "windows")
        set(_profile "s_5_0")
    else()
        set(_platform "linux")
        set(_profile "150")
    endif()
    add_custom_command(
        OUTPUT "${SH_OUTPUT}"
        COMMAND mx_shaderc
            -f "${SH_INPUT}"
            -o "${SH_OUTPUT}"
            --type ${SH_TYPE}
            --platform ${_platform}
            -p ${_profile}
            -O 3
            --varyingdef "${SH_VARYING}"
            --bin2c "${SH_ARRAY_NAME}"
            -i "${BGFX_DIR}/src"
        DEPENDS mx_shaderc "${SH_INPUT}" "${SH_VARYING}"
        COMMENT "Compiling bgfx ${_platform} (${_profile}) shader ${SH_ARRAY_NAME} -> ${SH_OUTPUT}"
        VERBATIM
    )
endfunction()
