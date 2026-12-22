cmake_minimum_required(VERSION 3.21)
cmake_policy(SET CMP0091 NEW)
project(MxGeoMeshRender VERSION 1.0.0 LANGUAGES CXX)

# ==============================================================================
# MxGeoMeshRender：几何内核 + 草图约束求解 + 自研网格剖分 + bgfx 渲染视口
# 独立工程，不依赖任何多体动力学引擎
# ==============================================================================

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "MxGeoMeshRender 需要 64 位编译工具链")
endif()
if(WIN32 AND NOT MSVC)
    message(FATAL_ERROR "Windows 下请使用 64 位 MSVC（Visual Studio 2019/2022 x64）")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# 只使用 Eigen 的 MPL-2.0 许可模块
add_compile_definitions(EIGEN_MPL2_ONLY)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

if(MSVC)
    add_compile_options(/utf-8 /MP)
    add_compile_definitions(NOMINMAX _HAS_STD_BYTE=0 _CRT_SECURE_NO_WARNINGS)
endif()

option(MXGMR_BUILD_DEMO "编译演示查看器 MxGeoMeshViewer" ON)

# ==============================================================================
# 1. 第三方依赖路径（默认 third_party/sdk，可用环境变量或 -D 覆盖）
# ==============================================================================
set(_MXGMR_SDK_DEFAULT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk")
if(DEFINED ENV{MX_THIRDPARTY_ROOT} AND IS_DIRECTORY "$ENV{MX_THIRDPARTY_ROOT}")
    set(_MXGMR_SDK_DEFAULT "$ENV{MX_THIRDPARTY_ROOT}")
endif()
set(MX_THIRDPARTY_ROOT "${_MXGMR_SDK_DEFAULT}" CACHE PATH "第三方 SDK 根目录（Qt / QtADS / OCCT / oneTBB / FreeType / Eigen / bgfx）")

macro(mxgmr_sdk_path _var _sub _env _doc)
    set(_def "${MX_THIRDPARTY_ROOT}/${_sub}")
    if(DEFINED ENV{${_env}} AND IS_DIRECTORY "$ENV{${_env}}")
        set(_def "$ENV{${_env}}")
    endif()
    set(${_var} "${_def}" CACHE PATH "${_doc}")
endmacro()

mxgmr_sdk_path(MX_QT_ROOT    Qt                MX_QT_ROOT    "Qt 5.15 安装前缀")
mxgmr_sdk_path(MX_QTADS_ROOT QtAdvancedDocking MX_QTADS_ROOT "QtADS 4.4 安装前缀")
mxgmr_sdk_path(MX_OCCT_ROOT  OpenCASCADE_1     MX_OCCT_ROOT  "OpenCASCADE 7.9 安装前缀")
mxgmr_sdk_path(MX_TBB_ROOT   oneTBB            MX_TBB_ROOT   "oneTBB 安装前缀")
mxgmr_sdk_path(MX_FT_ROOT    FreeType          MX_FT_ROOT    "FreeType 安装前缀")
mxgmr_sdk_path(MX_EIGEN_DIR  eigen             MX_EIGEN_DIR  "Eigen 3.4 头文件目录")
mxgmr_sdk_path(MX_BGFX_SDK_DIR bgfx_sdk        MX_BGFX_SDK_DIR "bx / bimg / bgfx 源码目录")

if(NOT EXISTS "${MX_EIGEN_DIR}/Eigen/Core")
    message(FATAL_ERROR "未找到 Eigen：${MX_EIGEN_DIR}。请先解压第三方 SDK 到 third_party/sdk，详见 README.md")
endif()
if(NOT EXISTS "${MX_OCCT_ROOT}/include/STEPCAFControl_Reader.hxx")
    message(FATAL_ERROR "未找到 OpenCASCADE 头文件：${MX_OCCT_ROOT}/include")
endif()

if(EXISTS "${MX_QT_ROOT}/lib/cmake/Qt5/Qt5Config.cmake")
    set(Qt5_DIR "${MX_QT_ROOT}/lib/cmake/Qt5" CACHE PATH "Qt5 CMake config directory" FORCE)
endif()
list(PREPEND CMAKE_PREFIX_PATH "${MX_QT_ROOT}")
find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets Svg Network)
find_package(Threads REQUIRED)

add_library(MxThirdParty::QtADS SHARED IMPORTED)
if(WIN32)
    if(NOT EXISTS "${MX_QTADS_ROOT}/lib/qtadvanceddocking.lib")
        message(FATAL_ERROR "未找到 QtADS：${MX_QTADS_ROOT}/lib/qtadvanceddocking.lib")
    endif()
    set_target_properties(MxThirdParty::QtADS PROPERTIES
        IMPORTED_IMPLIB   "${MX_QTADS_ROOT}/lib/qtadvanceddocking.lib"
        IMPORTED_LOCATION "${MX_QTADS_ROOT}/bin/qtadvanceddocking.dll"
        INTERFACE_INCLUDE_DIRECTORIES "${MX_QTADS_ROOT}/include")
else()
    find_library(MX_QTADS_SO NAMES qtadvanceddocking qt5advanceddocking PATHS "${MX_QTADS_ROOT}/lib" NO_DEFAULT_PATH)
    set_target_properties(MxThirdParty::QtADS PROPERTIES
        IMPORTED_LOCATION "${MX_QTADS_SO}"
        INTERFACE_INCLUDE_DIRECTORIES "${MX_QTADS_ROOT}/include")
endif()

# ==============================================================================
# 2. bgfx（Windows 默认 Direct3D 11）+ 离线 HLSL 着色器编译
# ==============================================================================
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/BgfxSdk.cmake")

set(MX_SHADER_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(MX_SHADER_GEN_DIR "${CMAKE_BINARY_DIR}/generated_shaders")
set(MX_VARYING_DEF    "${MX_SHADER_SRC_DIR}/varying.def.sc")
set(MX_GENERATED_SHADER_HEADERS "")
macro(mx_register_shader _type _stem)
    set(_out_hdr "${MX_SHADER_GEN_DIR}/${_stem}.bin.h")
    mx_compile_bgfx_shader(
        TYPE       "${_type}"
        INPUT      "${MX_SHADER_SRC_DIR}/${_stem}.sc"
        VARYING    "${MX_VARYING_DEF}"
        ARRAY_NAME "g_${_stem}"
        OUTPUT     "${_out_hdr}")
    list(APPEND MX_GENERATED_SHADER_HEADERS "${_out_hdr}")
endmacro()

mx_register_shader(v vs_cad_solid)
mx_register_shader(v vs_cad_instanced)
mx_register_shader(v vs_oit_instanced)
mx_register_shader(f fs_cad_solid)
mx_register_shader(f fs_oit_accum)
mx_register_shader(v vs_fullscreen)
mx_register_shader(f fs_oit_blit)
mx_register_shader(f fs_sky_bg)
mx_register_shader(f fs_hud_logo)
mx_register_shader(v vs_cad_edge)
mx_register_shader(v vs_cad_edge_instanced)
mx_register_shader(f fs_cad_edge)
mx_register_shader(v vs_pick_id)
mx_register_shader(v vs_pick_id_instanced)
mx_register_shader(f fs_pick_id)
add_custom_target(mx_compiled_shaders DEPENDS ${MX_GENERATED_SHADER_HEADERS})

# ==============================================================================
# 3. MxFoundation：撤销栈、约束协议类型、界面基础控件与后台任务进度
# ==============================================================================
file(GLOB_RECURSE MXGMR_FOUNDATION_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/*.cpp")
list(FILTER MXGMR_FOUNDATION_SOURCES EXCLUDE REGEX ".*/Chrome/Win32/.*")
add_library(MxFoundation STATIC
    ${MXGMR_FOUNDATION_SOURCES}
    src/PluginBridge/MxHostProviders.h
    src/PluginBridge/MxHostProviders.cpp
    src/UiShell/MxAsyncTaskRunner.h
    src/UiShell/MxAsyncTaskRunner.cpp)
set_target_properties(MxFoundation PROPERTIES AUTOMOC ON)
target_compile_definitions(MxFoundation PUBLIC BUILD_STATIC)
target_include_directories(MxFoundation PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/ChromeCompat"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/Chrome/Common"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/Chrome/CommonWidgets"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/Chrome/GUIFoundation"
    "${MX_EIGEN_DIR}")
target_link_libraries(MxFoundation PUBLIC
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Svg Qt5::Network
    MxThirdParty::QtADS Threads::Threads)
if(WIN32)
    target_link_libraries(MxFoundation PUBLIC dwmapi user32 gdi32)
else()
    target_link_libraries(MxFoundation PUBLIC ${CMAKE_DL_LIBS})
endif()

# ==============================================================================
# 4. MxGeoKernel：OpenCASCADE 享元装配文档、参数化特征、布尔、测量与 STEP/IGES/STL 交换
# ==============================================================================
set(MX_OCCT_LIBS
    TKDESTEP TKDEIGES TKDEGLTF TKDEOBJ TKDESTL TKRWMesh
    TKBinXCAF TKXmlXCAF TKBin TKXml TKBinL TKXmlL
    TKDE TKXSBase TKXCAF TKLCAF TKCAF TKCDF TKV3d TKService
    TKMesh TKShHealing TKBO TKBool TKPrim TKFillet TKOffset
    TKTopAlgo TKGeomAlgo TKBRep TKGeomBase TKG3d TKG2d TKMath TKernel)
set(MX_OCCT_LIB_PATHS "")
foreach(_tk ${MX_OCCT_LIBS})
    if(WIN32 AND EXISTS "${MX_OCCT_ROOT}/lib/${_tk}.lib")
        list(APPEND MX_OCCT_LIB_PATHS "${MX_OCCT_ROOT}/lib/${_tk}.lib")
    elseif(NOT WIN32 AND EXISTS "${MX_OCCT_ROOT}/lib/lib${_tk}.so")
        list(APPEND MX_OCCT_LIB_PATHS "${MX_OCCT_ROOT}/lib/lib${_tk}.so")
    endif()
endforeach()

add_library(MxGeoKernel STATIC
    src/GeoKernel/MxCadAdvancedTypes.h
    src/GeoKernel/MxAssemblyDocument.h
    src/GeoKernel/MxAssemblyDocument.cpp
    src/GeoKernel/MxParametricModeling.cpp
    src/GeoKernel/MxNxFeatures.cpp
    src/GeoKernel/MxFeaturePreviewBuilders.cpp
    src/GeoKernel/MxDatumAndHistoryEngine.cpp
    src/GeoKernel/MxFreeformSurfaceFeatures.cpp
    src/GeoKernel/MxDetailAndMateEngine.cpp)
target_include_directories(MxGeoKernel PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${MX_OCCT_ROOT}/include"
    ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
target_link_libraries(MxGeoKernel PUBLIC Qt5::Core Qt5::Gui ${MX_OCCT_LIB_PATHS})
if(MSVC)
    target_compile_options(MxGeoKernel PRIVATE /bigobj)
endif()

# ==============================================================================
# 5. MxGcsSolver + MxSketch：自研二维/三维几何约束求解与草图转实体
# ==============================================================================
add_library(MxGcsSolver STATIC
    src/GcsSolver/MxGcsSolver.h
    src/GcsSolver/MxGcsSolver.cpp)
target_include_directories(MxGcsSolver PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(MxGcsSolver PUBLIC MxFoundation)

add_library(MxSketch STATIC
    src/Sketch/MxSketchDocument.h
    src/Sketch/MxSketchDocument.cpp
    src/Sketch/MxSketchCurveEditAndAnnot.cpp)
target_include_directories(MxSketch PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(MxSketch PUBLIC MxGcsSolver MxGeoKernel)

# ==============================================================================
# 6. MxMeshKernel：自研 1D/2D/3D 网格剖分、Tet10 二阶解缠、质量修复与 INP 导出
# ==============================================================================
add_library(MxMeshKernel STATIC
    src/MeshKernel/MxMeshTypes.h
    src/MeshKernel/MxExactPredicates.h
    src/MeshKernel/MxExactPredicates.cpp
    src/MeshKernel/MxMeshEngine.h
    src/MeshKernel/MxMeshEngine.cpp)
target_include_directories(MxMeshKernel PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(MxMeshKernel PUBLIC MxGeoKernel)
if(MSVC)
    target_compile_options(MxMeshKernel PRIVATE /bigobj)
endif()

# ==============================================================================
# 7. MxRenderBgfx：多视口 D3D11、加权 OIT 半透明、实例化、GPU ID 拾取、坐标轴与变换手柄
# ==============================================================================
add_library(MxRenderBgfx STATIC
    src/RenderBgfx/MxCamera.h
    src/RenderBgfx/MxCamera.cpp
    src/RenderBgfx/MxPostOverlayTypes.h
    src/RenderBgfx/MxPostOverlayBuilder.cpp
    src/RenderBgfx/MxTransformGizmo.h
    src/RenderBgfx/MxTransformGizmo.cpp
    src/RenderBgfx/MxBgfxContext.h
    src/RenderBgfx/MxBgfxContext.cpp
    src/RenderBgfx/MxBgfxViewport.h
    src/RenderBgfx/MxBgfxViewport.cpp
    src/UiShell/MxParamWidgets.h
    src/UiShell/MxParamWidgets.cpp)
set_target_properties(MxRenderBgfx PROPERTIES AUTOMOC ON)
add_dependencies(MxRenderBgfx mx_compiled_shaders)
target_include_directories(MxRenderBgfx PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${MX_SHADER_GEN_DIR}")
target_link_libraries(MxRenderBgfx
    PUBLIC  bgfx_headers MxMeshKernel MxSketch MxGcsSolver MxGeoKernel MxFoundation
    PRIVATE bgfx)
if(MSVC)
    target_compile_options(MxRenderBgfx PRIVATE /bigobj)
endif()

# 汇总接口目标：业务程序只需 target_link_libraries(xxx PRIVATE MxGeoMeshRender::All)
add_library(MxGeoMeshRenderAll INTERFACE)
target_link_libraries(MxGeoMeshRenderAll INTERFACE
    MxRenderBgfx MxMeshKernel MxSketch MxGcsSolver MxGeoKernel MxFoundation)
add_library(MxGeoMeshRender::All ALIAS MxGeoMeshRenderAll)

# 运行期需要的 Qt 资源（视口品牌水印与基础控件图标），由可执行程序编入
set(MXGMR_RESOURCE_QRC "${CMAKE_CURRENT_SOURCE_DIR}/resources/mxgmr_resources.qrc")

# 把运行库复制到可执行程序目录
function(mxgmr_deploy_runtime _target)
    if(NOT WIN32)
        return()
    endif()
    set(_out "$<TARGET_FILE_DIR:${_target}>")
    add_custom_command(TARGET ${_target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${_out}/platforms"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${_out}/imageformats"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:Qt5::Core>" "$<TARGET_FILE:Qt5::Gui>" "$<TARGET_FILE:Qt5::Widgets>"
            "$<TARGET_FILE:Qt5::Svg>" "$<TARGET_FILE:Qt5::Network>"
            "${MX_QTADS_ROOT}/bin/qtadvanceddocking.dll"
            "${_out}/"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE_DIR:Qt5::Core>/../plugins/platforms/qwindows.dll" "${_out}/platforms/"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE_DIR:Qt5::Core>/../plugins/imageformats/qsvg.dll" "${_out}/imageformats/"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${MX_OCCT_ROOT}/bin" "${_out}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${MX_TBB_ROOT}/bin"  "${_out}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${MX_FT_ROOT}/bin"   "${_out}"
        COMMENT "复制 Qt / QtADS / OpenCASCADE / oneTBB / FreeType 运行库"
        VERBATIM)
endfunction()

# ==============================================================================
# 8. 演示查看器：导入模型、基本体、网格剖分、显示模式、剖切、拾取与导出
# ==============================================================================
if(MXGMR_BUILD_DEMO)
    add_executable(MxGeoMeshViewer WIN32
        examples/demo_viewer/main.cpp
        examples/demo_viewer/DemoMainWindow.h
        examples/demo_viewer/DemoMainWindow.cpp
        ${MXGMR_RESOURCE_QRC})
    set_target_properties(MxGeoMeshViewer PROPERTIES AUTOMOC ON AUTORCC ON)
    target_link_libraries(MxGeoMeshViewer PRIVATE MxGeoMeshRender::All)
    mxgmr_deploy_runtime(MxGeoMeshViewer)
endif()

# ==============================================================================
# 9. 安装：静态库 + 头文件 + 着色器头 + 资源，供其他工程直接引用
# ==============================================================================
include(GNUInstallDirs)
install(TARGETS MxFoundation MxGeoKernel MxGcsSolver MxSketch MxMeshKernel MxRenderBgfx bx bimg bgfx
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY src/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MxGeoMeshRender FILES_MATCHING PATTERN "*.h")
install(DIRECTORY "${MX_SHADER_GEN_DIR}/" DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MxGeoMeshRender/generated_shaders)
install(DIRECTORY resources/ DESTINATION share/MxGeoMeshRender/resources)
if(MXGMR_BUILD_DEMO)
    install(TARGETS MxGeoMeshViewer RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
