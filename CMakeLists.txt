cmake_minimum_required(VERSION 3.21)
project(MxStudioNext VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR (WIN32 AND NOT MSVC))
    message(FATAL_ERROR "MxStudioNext requires a 64-bit MSVC toolchain on Windows.")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

if(MSVC)
    add_compile_options(/utf-8 /MP /Zi)
    add_link_options(/DEBUG)
    add_compile_definitions(NOMINMAX _HAS_STD_BYTE=0 _CRT_SECURE_NO_WARNINGS)
endif()

# ==============================================================================
# 1. Shared Read-Only Open-Source Third-Party SDK Paths (ZERO Rebuild* Blackboxes!)
# ==============================================================================
set(MX_THIRDPARTY_ROOT "E:/codex/UG/mxmotion/.local/base-ws-20261127/ThirdLib/thirdparty_release"
    CACHE PATH "Read-only open-source thirdparty root (Qt5, QtADS, OCCT 7.9.1, TBB, FreeType)")

set(MX_QT_ROOT    "${MX_THIRDPARTY_ROOT}/Qt"                CACHE PATH "Qt 5.15 prefix")
set(MX_QTADS_ROOT "${MX_THIRDPARTY_ROOT}/QtAdvancedDocking" CACHE PATH "QtADS 4.4.1 prefix")
set(MX_OCCT_ROOT  "${MX_THIRDPARTY_ROOT}/OpenCASCADE_1"     CACHE PATH "OpenCASCADE 7.9.1 prefix")
set(MX_TBB_ROOT   "${MX_THIRDPARTY_ROOT}/oneTBB"            CACHE PATH "oneTBB prefix")
set(MX_FT_ROOT    "${MX_THIRDPARTY_ROOT}/FreeType"          CACHE PATH "FreeType prefix")
set(MX_RPRED_ROOT "${MX_THIRDPARTY_ROOT}/RobustPredicates"  CACHE PATH "Shewchuk RobustPredicates prefix")
set(_MX_DEFAULT_EIGEN_DIR "E:/codex/UG/mxmotion/motionengine/packages/eigen")
if(NOT EXISTS "${_MX_DEFAULT_EIGEN_DIR}/Eigen/Core")
    set(_MX_DEFAULT_EIGEN_DIR "D:/Program Files/Siemens/ChronoDev/eigen/include/eigen3")
endif()
set(MX_EIGEN_DIR "${_MX_DEFAULT_EIGEN_DIR}" CACHE PATH "Eigen3 3.4.0 include dir (ABI-matched with motionengine.dll)" FORCE)

list(PREPEND CMAKE_PREFIX_PATH "${MX_QT_ROOT}")
find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets Svg PrintSupport)

if(NOT EXISTS "${MX_OCCT_ROOT}/include/STEPCAFControl_Reader.hxx")
    message(FATAL_ERROR "OpenCASCADE 7.9.1 headers not found at ${MX_OCCT_ROOT}/include")
endif()
if(NOT EXISTS "${MX_QTADS_ROOT}/lib/qtadvanceddocking.lib")
    message(FATAL_ERROR "QtADS library not found at ${MX_QTADS_ROOT}/lib/qtadvanceddocking.lib")
endif()

add_library(MxThirdParty::QtADS SHARED IMPORTED)
set_target_properties(MxThirdParty::QtADS PROPERTIES
    IMPORTED_IMPLIB   "${MX_QTADS_ROOT}/lib/qtadvanceddocking.lib"
    IMPORTED_LOCATION "${MX_QTADS_ROOT}/bin/qtadvanceddocking.dll"
    INTERFACE_INCLUDE_DIRECTORIES "${MX_QTADS_ROOT}/include"
)

# ==============================================================================
# 2. bgfx (Direct3D 11 Primary) + Native Offline HLSL SM5.0 Shader Pipeline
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
        OUTPUT     "${_out_hdr}"
    )
    list(APPEND MX_GENERATED_SHADER_HEADERS "${_out_hdr}")
endmacro()

mx_register_shader(v vs_cad_solid)
mx_register_shader(v vs_cad_instanced)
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
# 3. MxFoundation — Undo Transaction Stack, GCS Protocol & Zero-Blackbox MxSim UI Chrome
# ==============================================================================
add_library(MxFoundation STATIC
    src/Foundation/MxUndoStack.h
    src/Foundation/MxUndoStack.cpp
    src/Foundation/MxGcsTypes.h
    src/Foundation/ChromeCompat/mModelStruct.h
    src/PluginBridge/MxHostProviders.h
    src/PluginBridge/MxHostProviders.cpp
    GUI/src/Common/mWorkbenchExtensionProvider.h
    GUI/src/Common/mWorkbenchExtensionProvider.cpp
    src/Foundation/ChromeCompat/UiMetrics.h
    src/Foundation/ChromeCompat/UiPalette.h
    src/Foundation/ChromeCompat/mAppConfiguration.h
    src/Foundation/ChromeCompat/mBasicEnum.h
    src/Foundation/ChromeCompat/mCalcLineEdit.h
    src/Foundation/ChromeCompat/mCheckComboBox.h
    src/Foundation/ChromeCompat/mDockLayoutManager.h
    src/Foundation/ChromeCompat/mGlobalSignals.h
    src/Foundation/ChromeCompat/mGroupBox.h
    src/Foundation/ChromeCompat/mRibbonButton.h
    src/Foundation/ChromeCompat/mUiMenu.h
    src/Foundation/ChromeCompat/RibbonControls.cpp
    GUI/src/Common/mWindowTitleBar.h
    GUI/src/Common/mWindowTitleBar.cpp
    GUI/src/Common/mFramelessWindowHelper.h
    GUI/src/Common/mFramelessWindowHelper.cpp
    GUI/src/Common/mFramelessDialog.h
    GUI/src/Common/mFramelessDialog.cpp
    GUI/src/Common/mFramelessMessageBox.h
    GUI/src/Common/mFramelessMessageBox.cpp
    GUI/src/Common/mRibbonWidget.h
    GUI/src/Common/mRibbonWidget.cpp
    GUI/src/Common/MyTabBar.h
    GUI/src/Common/MyTabBar.cpp
    GUI/src/Common/mUiStyle.h
    GUI/src/Common/mUiStyle.cpp
    GUI/src/Common/ThemeManager.h
    GUI/src/Common/ThemeManager.cpp
    GUI/src/GUIFoundation/mFloatingDockFrameless.h
    GUI/src/GUIFoundation/mFloatingDockFrameless.cpp
    GUI/src/CommonWidgets/mFoldSection.h
    GUI/src/CommonWidgets/mFoldSection.cpp
)
set_target_properties(MxFoundation PROPERTIES AUTOMOC ON)
target_compile_definitions(MxFoundation PUBLIC BUILD_STATIC)
target_include_directories(MxFoundation PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/ChromeCompat"
    "${CMAKE_CURRENT_SOURCE_DIR}/GUI/src/Common"
    "${CMAKE_CURRENT_SOURCE_DIR}/GUI/src/CommonWidgets"
    "${CMAKE_CURRENT_SOURCE_DIR}/GUI/src/GUIFoundation"
)
if(EXISTS "${MX_EIGEN_DIR}")
    target_include_directories(MxFoundation PUBLIC "${MX_EIGEN_DIR}")
endif()
target_link_libraries(MxFoundation PUBLIC
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::Svg
    MxThirdParty::QtADS
    dwmapi
    user32
    gdi32
)

# ==============================================================================
# 4. MxGeoKernel — OpenCASCADE 7.9.1 XCAF Flyweight Assembly & Analytic Feature Kernel
# ==============================================================================
set(MX_OCCT_LIBS
    TKDESTEP
    TKDEIGES
    TKDE
    TKXSBase
    TKXCAF
    TKLCAF
    TKCAF
    TKCDF
    TKV3d
    TKService
    TKMesh
    TKShHealing
    TKBO
    TKBool
    TKPrim
    TKFillet
    TKOffset
    TKTopAlgo
    TKGeomAlgo
    TKBRep
    TKGeomBase
    TKG3d
    TKG2d
    TKMath
    TKernel
)
set(MX_OCCT_LIB_PATHS "")
foreach(_tk ${MX_OCCT_LIBS})
    list(APPEND MX_OCCT_LIB_PATHS "${MX_OCCT_ROOT}/lib/${_tk}.lib")
endforeach()

add_library(MxGeoKernel STATIC
    src/GeoKernel/MxAssemblyDocument.h
    src/GeoKernel/MxAssemblyDocument.cpp
    src/GeoKernel/MxParametricModeling.cpp
)
target_include_directories(MxGeoKernel PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${MX_OCCT_ROOT}/include"
)
target_link_libraries(MxGeoKernel PUBLIC
    Qt5::Core
    Qt5::Gui
    ${MX_OCCT_LIB_PATHS}
)

# ==============================================================================
# 4B. MxGcsSolver & MxSketch — Self-Developed 2D/3D Constraint Solver & Sketch-to-BRep
# ==============================================================================
add_library(MxGcsSolver STATIC
    src/GcsSolver/MxGcsSolver.h
    src/GcsSolver/MxGcsSolver.cpp
)
target_include_directories(MxGcsSolver PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(MxGcsSolver PUBLIC MxFoundation)

add_library(MxSketch STATIC
    src/Sketch/MxSketchDocument.h
    src/Sketch/MxSketchDocument.cpp
)
target_include_directories(MxSketch PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(MxSketch PUBLIC MxGcsSolver MxGeoKernel)

# ==============================================================================
# 4C. MxMeshKernel — Self-Developed Stateless 1D/2D/3D Meshing, Tet10 Untangling & RBE Engine
# ==============================================================================
add_library(MxMeshKernel STATIC
    src/MeshKernel/MxMeshTypes.h
    src/MeshKernel/MxMeshEngine.h
    src/MeshKernel/MxMeshEngine.cpp
)
target_include_directories(MxMeshKernel PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${MX_RPRED_ROOT}/include"
)
target_link_libraries(MxMeshKernel PUBLIC
    MxGeoKernel
    "${MX_RPRED_ROOT}/lib/RobustPredicates.lib"
)

# ==============================================================================
# 4D. MxMotionCore — Unified Multibody Dynamics, Multiphysics, CMS Modal & Stress Recovery Core
# ==============================================================================
set(MX_MOTION_EXT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/GUI/src/Extensions/Motion")
set(MX_MOTIONENGINE_DIR "${MX_MOTION_EXT_DIR}/MotionEngine")
if(NOT EXISTS "${MX_MOTIONENGINE_DIR}/lib/motionengine.lib")
    set(MX_MOTIONENGINE_DIR "E:/codex/UG/mxmotion/GUI/src/Extensions/Motion/MotionEngine")
endif()

add_library(MxMotionCore STATIC
    src/MotionCore/MxInMemoryAutoFlexReduction.cpp
    src/MotionCore/MxFlexStressRecovery.h
    src/MotionCore/MxFlexStressRecovery.cpp
    src/MotionCore/MxNextMotionBridge.h
    src/MotionCore/MxNextMotionBridge.cpp
    "${MX_MOTION_EXT_DIR}/Engine/FemMesh.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/FlexModalBasis.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/FlexResultScalars.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/MotionLinearizationEngine.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/MotionPostSignalAnalyzer.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/MotionVelocityCurveForce.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMnfPreview.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeModalRadau.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionActuators.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionDiagnostics.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionDocument.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionFlex.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionKinematics.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionLoadExport.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionPid.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionProjection.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionResults.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionSensors.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionSolver.cpp"
    "${MX_MOTION_EXT_DIR}/Engine/NativeMotionStatics.cpp"
    "${MX_MOTION_EXT_DIR}/UI/MotionFloatingTheme.cpp"
    "${MX_MOTION_EXT_DIR}/UI/MotionReportBuilderDialog.cpp"
    "${MX_MOTION_EXT_DIR}/UI/MultiphysicsSchematicDialog.cpp"
    "${MX_MOTION_EXT_DIR}/UI/NativeMotionTypedPanels.cpp"
)
set_target_properties(MxMotionCore PROPERTIES AUTOMOC ON)
target_compile_options(MxMotionCore PRIVATE /bigobj /Zc:__cplusplus /wd4828 /wd4819)
target_compile_definitions(MxMotionCore PUBLIC
    MX_EXT_MOTION_LIB
    MX_HAS_BODY_DRIVES=1
    EIGEN_DONT_PARALLELIZE
    _ENABLE_EXTENDED_ALIGNED_STORAGE
    _USE_MATH_DEFINES
)
target_include_directories(MxMotionCore PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${MX_MOTION_EXT_DIR}"
    "${MX_MOTION_EXT_DIR}/Data"
    "${MX_MOTION_EXT_DIR}/Engine"
    "${MX_MOTION_EXT_DIR}/UI"
    "${MX_MOTIONENGINE_DIR}/include"
)
target_link_libraries(MxMotionCore PUBLIC
    MxMeshKernel
    MxGeoKernel
    MxFoundation
    Qt5::PrintSupport
    "${MX_MOTIONENGINE_DIR}/lib/motionengine.lib"
    "${MX_MOTIONENGINE_DIR}/lib/MotionEngine_modal.lib"
)

# ==============================================================================
# 5. MxRenderBgfx — Multi-Viewport D3D11 SwapChain, Weighted OIT, Instancing & GPU ID Pick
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
)
set_target_properties(MxRenderBgfx PROPERTIES AUTOMOC ON)
add_dependencies(MxRenderBgfx mx_compiled_shaders)
target_include_directories(MxRenderBgfx PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${MX_SHADER_GEN_DIR}"
)
target_link_libraries(MxRenderBgfx
    PUBLIC
        bgfx_headers
        MxMeshKernel
        MxSketch
        MxGcsSolver
        MxGeoKernel
        MxFoundation
    PRIVATE
        bgfx
)

# ==============================================================================
# 6. MxStudio — Next-Gen Desktop Workstation Executable + M0/M1 Automated Smoke Suite
# ==============================================================================
set(MX_MAIN_RCC_OUT "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/mMainWidgets.rcc")
add_custom_command(
    OUTPUT "${MX_MAIN_RCC_OUT}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    COMMAND Qt5::rcc --binary -o "${MX_MAIN_RCC_OUT}" "${CMAKE_CURRENT_SOURCE_DIR}/GUI/resource/mMainWidgets.qrc"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/GUI/resource/mMainWidgets.qrc"
    COMMENT "Compiling binary UI resource bundle mMainWidgets.rcc"
    VERBATIM
)
add_custom_target(mx_main_rcc DEPENDS "${MX_MAIN_RCC_OUT}")

add_executable(MxStudio WIN32
    src/UiShell/MxMainWindow.h
    src/UiShell/MxMainWindow.cpp
    src/MotionWorkbench/MxMotionPlotDockWidget.h
    src/MotionWorkbench/MxMotionPlotDockWidget.cpp
    src/MotionWorkbench/MxMotionWorkbench.h
    src/MotionWorkbench/MxMotionWorkbench.cpp
    src/MotionWorkbench/MxMotionWorkbenchPanels.cpp
    tests/M0SmokeRunner.h
    tests/M0SmokeRunner.cpp
    tests/M1M2SmokeRunner.h
    tests/M1M2SmokeRunner.cpp
    tests/M3MeshSmokeRunner.h
    tests/M3MeshSmokeRunner.cpp
    tests/M4MotionSmokeRunner.h
    tests/M4MotionSmokeRunner.cpp
    src/main.cpp
    GUI/src/Extensions/Motion/MotionResources.qrc
)
set_target_properties(MxStudio PROPERTIES AUTOMOC ON AUTORCC ON ENABLE_EXPORTS ON)

add_library(MxExt_MotionNext SHARED
    src/PluginBridge/MxExtMotionNextDll.cpp
)
add_dependencies(MxStudio mx_main_rcc MxExt_MotionNext)
target_include_directories(MxStudio PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)
target_link_libraries(MxStudio PRIVATE
    MxMotionCore
    MxRenderBgfx
    MxMeshKernel
    MxSketch
    MxGcsSolver
    MxGeoKernel
    MxFoundation
    psapi
)

# Deploy Open-Source Runtime DLLs (Qt5, QtADS, OCCT 7.9.1, TBB, FreeType — ZERO Rebuild* DLLs!)
add_custom_command(TARGET MxStudio POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/platforms"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/imageformats"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:Qt5::Core>"
        "$<TARGET_FILE:Qt5::Gui>"
        "$<TARGET_FILE:Qt5::Widgets>"
        "$<TARGET_FILE:Qt5::Svg>"
        "$<TARGET_FILE:Qt5::PrintSupport>"
        "${MX_QTADS_ROOT}/bin/qtadvanceddocking.dll"
        "${MX_RPRED_ROOT}/bin/RobustPredicates.dll"
        "${MX_MOTIONENGINE_DIR}/bin/motionengine.dll"
        "${MX_MOTIONENGINE_DIR}/bin/MotionEngine_modal.dll"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE_DIR:Qt5::Core>/../plugins/platforms/qwindows.dll"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/platforms/"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE_DIR:Qt5::Core>/../plugins/imageformats/qsvg.dll"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/imageformats/"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${MX_OCCT_ROOT}/bin"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${MX_TBB_ROOT}/bin"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${MX_FT_ROOT}/bin"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    COMMENT "Staging open-source runtime DLLs (Qt5, QtADS, OCCT 7.9.1, oneTBB, FreeType) into build/bin"
    VERBATIM
)

include(CTest)
enable_testing()
add_test(
    NAME m0_next_arch_smoke
    COMMAND MxStudio --m0-smoke "${CMAKE_BINARY_DIR}/m0_smoke_out"
)
set_tests_properties(m0_next_arch_smoke PROPERTIES LABELS "desktop;m0")

add_test(
    NAME m1_m2_modeling_sketch_smoke
    COMMAND MxStudio --m1-m2-smoke "${CMAKE_BINARY_DIR}/m1_m2_smoke_out"
)
set_tests_properties(m1_m2_modeling_sketch_smoke PROPERTIES LABELS "desktop;m1;m2")

add_test(
    NAME m3_self_meshing_smoke
    COMMAND MxStudio --m3-mesh-smoke "${CMAKE_BINARY_DIR}/m3_mesh_smoke_out"
)
set_tests_properties(m3_self_meshing_smoke PROPERTIES LABELS "desktop;m3")

add_test(
    NAME m4_multibody_post_unification_smoke
    COMMAND MxStudio --m4-motion-smoke "${CMAKE_BINARY_DIR}/m4_motion_smoke_out"
)
set_tests_properties(m4_multibody_post_unification_smoke PROPERTIES LABELS "desktop;m4")
