cmake_minimum_required(VERSION 3.21)
cmake_policy(SET CMP0091 NEW)
project(MxMotion VERSION 1.0.0 LANGUAGES CXX)

if(WIN32)
    enable_language(RC)
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "MxSim.Motion requires a 64-bit toolchain (x86_64 / ARM64 / LoongArch64 / SW64).")
endif()
if(WIN32 AND NOT MSVC)
    message(FATAL_ERROR "MxSim.Motion requires a 64-bit MSVC toolchain on Windows.")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# 强制锁定 Eigen 仅使用 MPL-2.0 许可证模块，从编译期彻底阻断任何 LGPL/GPL 模块混入
add_compile_definitions(EIGEN_MPL2_ONLY)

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
find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets Svg PrintSupport Network)
find_package(Threads REQUIRED)

if(NOT EXISTS "${MX_OCCT_ROOT}/include/STEPCAFControl_Reader.hxx")
    message(FATAL_ERROR "OpenCASCADE 7.9.1 headers not found at ${MX_OCCT_ROOT}/include")
endif()

add_library(MxThirdParty::QtADS SHARED IMPORTED)
if(WIN32)
    if(NOT EXISTS "${MX_QTADS_ROOT}/lib/qtadvanceddocking.lib")
        message(FATAL_ERROR "QtADS library not found at ${MX_QTADS_ROOT}/lib/qtadvanceddocking.lib")
    endif()
    set_target_properties(MxThirdParty::QtADS PROPERTIES
        IMPORTED_IMPLIB   "${MX_QTADS_ROOT}/lib/qtadvanceddocking.lib"
        IMPORTED_LOCATION "${MX_QTADS_ROOT}/bin/qtadvanceddocking.dll"
        INTERFACE_INCLUDE_DIRECTORIES "${MX_QTADS_ROOT}/include"
    )
else()
    find_library(MX_QTADS_SO NAMES qtadvanceddocking qt5advanceddocking PATHS "${MX_QTADS_ROOT}/lib" NO_DEFAULT_PATH)
    set_target_properties(MxThirdParty::QtADS PROPERTIES
        IMPORTED_LOCATION "${MX_QTADS_SO}"
        INTERFACE_INCLUDE_DIRECTORIES "${MX_QTADS_ROOT}/include"
    )
endif()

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
# 3. MxFoundation — Undo Transaction Stack, GCS Protocol & Zero-Blackbox MxSim UI Chrome
# ==============================================================================
add_library(MxFoundation STATIC
    src/Foundation/MxUndoStack.h
    src/Foundation/MxUndoStack.cpp
    src/Foundation/MxGcsTypes.h
    src/Foundation/MxLicenseManager.h
    src/Foundation/MxLicenseManager.cpp
    src/Foundation/MxDomesticCompliance.h
    src/Foundation/MxDomesticCompliance.cpp
    src/Foundation/Chrome/Common/mDES.h
    src/Foundation/Chrome/Common/mDES.cpp
    src/Foundation/ChromeCompat/mModelStruct.h
    src/PluginBridge/MxHostProviders.h
    src/PluginBridge/MxHostProviders.cpp
    src/Foundation/Chrome/Common/mWorkbenchExtensionProvider.h
    src/Foundation/Chrome/Common/mWorkbenchExtensionProvider.cpp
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
    src/Foundation/Chrome/Common/mWindowTitleBar.h
    src/Foundation/Chrome/Common/mWindowTitleBar.cpp
    src/Foundation/Chrome/Common/mFramelessWindowHelper.h
    src/Foundation/Chrome/Common/mFramelessWindowHelper.cpp
    src/Foundation/Chrome/Common/mFramelessDialog.h
    src/Foundation/Chrome/Common/mFramelessDialog.cpp
    src/Foundation/Chrome/Common/mFramelessMessageBox.h
    src/Foundation/Chrome/Common/mFramelessMessageBox.cpp
    src/Foundation/Chrome/Common/mRibbonWidget.h
    src/Foundation/Chrome/Common/mRibbonWidget.cpp
    src/Foundation/Chrome/Common/MyTabBar.h
    src/Foundation/Chrome/Common/MyTabBar.cpp
    src/Foundation/Chrome/Common/mUiStyle.h
    src/Foundation/Chrome/Common/mUiStyle.cpp
    src/Foundation/Chrome/Common/ThemeManager.h
    src/Foundation/Chrome/Common/ThemeManager.cpp
    src/Foundation/Chrome/GUIFoundation/mFloatingDockFrameless.h
    src/Foundation/Chrome/GUIFoundation/mFloatingDockFrameless.cpp
    src/Foundation/Chrome/CommonWidgets/mFoldSection.h
    src/Foundation/Chrome/CommonWidgets/mFoldSection.cpp
    src/Foundation/Chrome/CommonWidgets/mParamBarStyle.h
    src/Foundation/Chrome/CommonWidgets/mParamBarStyle.cpp
    src/Foundation/Chrome/CommonWidgets/mParamPanelBase.h
    src/Foundation/Chrome/CommonWidgets/mParamPanelBase.cpp
    src/UiShell/MxAsyncTaskRunner.h
    src/UiShell/MxAsyncTaskRunner.cpp
)
set_target_properties(MxFoundation PROPERTIES AUTOMOC ON)
target_compile_definitions(MxFoundation PUBLIC BUILD_STATIC)
target_include_directories(MxFoundation PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/ChromeCompat"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/Chrome/Common"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/Chrome/CommonWidgets"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/Chrome/GUIFoundation"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/Chrome/Win32"
)
if(EXISTS "${MX_EIGEN_DIR}")
    target_include_directories(MxFoundation PUBLIC "${MX_EIGEN_DIR}")
endif()
target_link_libraries(MxFoundation PUBLIC
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::Svg
    Qt5::Network
    MxThirdParty::QtADS
    Threads::Threads
)
if(WIN32)
    target_link_libraries(MxFoundation PUBLIC dwmapi user32 gdi32)
else()
    target_link_libraries(MxFoundation PUBLIC ${CMAKE_DL_LIBS})
endif()

# ==============================================================================
# 4. MxGeoKernel — OpenCASCADE 7.9.1 XCAF Flyweight Assembly & Analytic Feature Kernel
# ==============================================================================
set(MX_OCCT_LIBS
    TKDESTEP
    TKDEIGES
    TKDEGLTF
    TKDEOBJ
    TKDESTL
    TKRWMesh
    TKBinXCAF
    TKXmlXCAF
    TKBin
    TKXml
    TKBinL
    TKXmlL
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
    if(WIN32)
        if(EXISTS "${MX_OCCT_ROOT}/lib/${_tk}.lib")
            list(APPEND MX_OCCT_LIB_PATHS "${MX_OCCT_ROOT}/lib/${_tk}.lib")
        endif()
    else()
        if(EXISTS "${MX_OCCT_ROOT}/lib/lib${_tk}.so")
            list(APPEND MX_OCCT_LIB_PATHS "${MX_OCCT_ROOT}/lib/lib${_tk}.so")
        endif()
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
    src/GeoKernel/MxDetailAndMateEngine.cpp
)
target_include_directories(MxGeoKernel PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${MX_OCCT_ROOT}/include"
    ${Qt5Gui_PRIVATE_INCLUDE_DIRS}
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
    src/Sketch/MxSketchCurveEditAndAnnot.cpp
)
target_include_directories(MxSketch PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(MxSketch PUBLIC MxGcsSolver MxGeoKernel)

# ==============================================================================
# 4C. MxMeshKernel — Self-Developed Stateless 1D/2D/3D Meshing, Tet10 Untangling & RBE Engine
# ==============================================================================
add_library(MxMeshKernel STATIC
    src/MeshKernel/MxMeshTypes.h
    src/MeshKernel/MxExactPredicates.h
    src/MeshKernel/MxExactPredicates.cpp
    src/MeshKernel/MxMeshEngine.h
    src/MeshKernel/MxMeshEngine.cpp
)
target_include_directories(MxMeshKernel PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(MxMeshKernel PUBLIC
    MxGeoKernel
)

# ==============================================================================
# 4D. MxMotionCore — Unified Multibody Dynamics, Multiphysics, CMS Modal & Stress Recovery Core
# ==============================================================================
set(MX_MOTION_EXT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/MotionCore")
set(MX_MOTIONENGINE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/MotionEngine")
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
    "${MX_MOTION_EXT_DIR}/UI/MotionJsonTemplateExporter.cpp"
    "${MX_MOTION_EXT_DIR}/UI/MotionMediaExporter.cpp"
    "${MX_MOTION_EXT_DIR}/UI/MotionReportBuilderDialog.cpp"
    "${MX_MOTION_EXT_DIR}/UI/MultiphysicsSchematicDialog.cpp"
    "${MX_MOTION_EXT_DIR}/UI/NativeMotionTypedPanels.cpp"
)
set_target_properties(MxMotionCore PROPERTIES AUTOMOC ON)
if(MSVC)
    target_compile_options(MxMotionCore PRIVATE /bigobj /Zc:__cplusplus /wd4828 /wd4819)
endif()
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
    ${Qt5Gui_PRIVATE_INCLUDE_DIRS}
)
target_link_libraries(MxMotionCore PUBLIC
    MxMeshKernel
    MxGeoKernel
    MxFoundation
    Qt5::PrintSupport
)
if(WIN32)
    target_link_libraries(MxMotionCore PUBLIC
        "${MX_MOTIONENGINE_DIR}/lib/motionengine.lib"
        "${MX_MOTIONENGINE_DIR}/lib/MotionEngine_modal.lib"
    )
else()
    target_link_libraries(MxMotionCore PUBLIC
        "${MX_MOTIONENGINE_DIR}/lib/libmotionengine.so"
        "${MX_MOTIONENGINE_DIR}/lib/libMotionEngine_modal.so"
    )
endif()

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
    src/UiShell/MxParamWidgets.h
    src/UiShell/MxParamWidgets.cpp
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
# 6. MxMotion — Next-Gen Desktop Workstation Executable + MotionLauncher + Smoke Suite
# ==============================================================================
set(MX_MAIN_RCC_OUT "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/mMainWidgets.rcc")
add_custom_command(
    OUTPUT "${MX_MAIN_RCC_OUT}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    COMMAND Qt5::rcc --binary -o "${MX_MAIN_RCC_OUT}" "${CMAKE_CURRENT_SOURCE_DIR}/resources/ui/mMainWidgets.qrc"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/ui/mMainWidgets.qrc"
    COMMENT "Compiling binary UI resource bundle mMainWidgets.rcc"
    VERBATIM
)
add_custom_target(mx_main_rcc DEPENDS "${MX_MAIN_RCC_OUT}")

set(MX_APP_RC_SOURCES "")
set(MX_LAUNCHER_RC_SOURCES "")
if(WIN32)
    set(MX_APP_RC_SOURCES resources/MxMotion.rc)
    set(MX_LAUNCHER_RC_SOURCES Launcher/logo.rc)
endif()

add_executable(MxMotion WIN32
    src/UiShell/MxWorkspaceSession.h
    src/UiShell/MxMainWindow.h
    src/UiShell/MxMainWindow.cpp
    src/UiShell/MxOutputInfoWindow.h
    src/UiShell/MxOutputInfoWindow.cpp
    src/UiShell/MxSelectInfoWindow.h
    src/UiShell/MxSelectInfoWindow.cpp
    src/UiShell/MxLicenseDialog.h
    src/UiShell/MxLicenseDialog.cpp
    src/UiShell/MxDomesticComplianceDialog.h
    src/UiShell/MxDomesticComplianceDialog.cpp
    src/UiShell/MxModelBrowserDock.h
    src/UiShell/MxModelBrowserDock.cpp
    src/UiShell/MxDefaultInspectorPanel.h
    src/UiShell/MxDefaultInspectorPanel.cpp
    src/UiShell/MxFeatureModelingPanel.h
    src/UiShell/MxFeatureModelingPanel.cpp
    src/UiShell/MxMaterialManagerPanel.h
    src/UiShell/MxMaterialManagerPanel.cpp
    src/UiShell/MxCaseLibraryDialog.h
    src/UiShell/MxCaseLibraryDialog.cpp
    src/GeometryWorkbench/MxGeometryWorkbench.h
    src/GeometryWorkbench/MxGeometryWorkbench.cpp
    src/GeometryWorkbench/MxGeometryInspectPanels.cpp
    src/GeometryWorkbench/MxAdvancedCadPanels.cpp
    src/SketchWorkbench/MxSketchWorkbench.h
    src/SketchWorkbench/MxSketchWorkbench.cpp
    src/MeshWorkbench/MxMeshWorkbench.h
    src/MeshWorkbench/MxMeshWorkbench.cpp
    src/MotionWorkbench/MxMotionPlotDockWidget.h
    src/MotionWorkbench/MxMotionPlotDockWidget.cpp
    src/MotionWorkbench/MxMotionBodyPickerWidget.h
    src/MotionWorkbench/MxMotionBodyPickerWidget.cpp
    src/MotionWorkbench/MxMotionWorkbench.h
    src/MotionWorkbench/MxMotionWorkbench.cpp
    src/MotionWorkbench/MxMotionPanelHelpers.h
    src/MotionWorkbench/MxMotionBodyPanels.cpp
    src/MotionWorkbench/MxMotionJointDrivePanels.cpp
    src/MotionWorkbench/MxMotionForceFlexPanels.cpp
    src/MotionWorkbench/MxMotionMultiphysicsPanels.cpp
    src/MotionWorkbench/MxMotionWorkbenchPanels.cpp
    src/MotionWorkbench/MxMotionCurvePanel.cpp
    src/MotionWorkbench/MxMotionLinearizationPanels.cpp
    src/MotionWorkbench/MxMotionLoadAndCoSimPanels.cpp
    src/MotionWorkbench/MxMotionDesignAndAutoPanels.cpp
    src/XiaoMai/MxXiaoMaiLlmClient.h
    src/XiaoMai/MxXiaoMaiLlmClient.cpp
    src/XiaoMai/MxXiaoMaiSessionStore.h
    src/XiaoMai/MxXiaoMaiSessionStore.cpp
    src/XiaoMai/MxXiaoMaiUndoAndAudit.h
    src/XiaoMai/MxXiaoMaiUndoAndAudit.cpp
    src/XiaoMai/MxXiaoMaiMcpBridge.h
    src/XiaoMai/MxXiaoMaiMcpBridge.cpp
    src/XiaoMai/MxXiaoMaiVerifier.h
    src/XiaoMai/MxXiaoMaiVerifier.cpp
    src/XiaoMai/MxXiaoMaiWorkflowState.h
    src/XiaoMai/MxXiaoMaiWorkflowState.cpp
    src/XiaoMai/MxXiaoMaiHitlCards.h
    src/XiaoMai/MxXiaoMaiHitlCards.cpp
    src/XiaoMai/MxXiaoMaiToolEngine.h
    src/XiaoMai/MxXiaoMaiToolEngine.cpp
    src/XiaoMai/MxXiaoMaiToolsGeoFull.cpp
    src/XiaoMai/MxXiaoMaiToolsMotionFull.cpp
    src/XiaoMai/MxXiaoMaiConfigDialog.h
    src/XiaoMai/MxXiaoMaiConfigDialog.cpp
    src/XiaoMai/MxXiaoMaiChatPanel.h
    src/XiaoMai/MxXiaoMaiChatPanel.cpp
    src/XiaoMai/MxXiaoMaiMascot.h
    src/XiaoMai/MxXiaoMaiMascot.cpp
    src/XiaoMai/MxXiaoMaiWorkbench.h
    src/XiaoMai/MxXiaoMaiWorkbench.cpp
    tests/M0SmokeRunner.h
    tests/M0SmokeRunner.cpp
    tests/M1M2SmokeRunner.h
    tests/M1M2SmokeRunner.cpp
    tests/M3MeshSmokeRunner.h
    tests/M3MeshSmokeRunner.cpp
    tests/M4MotionSmokeRunner.h
    tests/M4MotionSmokeRunner.cpp
    tests/M5MotionParitySmokeRunner.h
    tests/M5MotionParitySmokeRunner.cpp
    tests/XiaoMaiV2SmokeRunner.h
    tests/XiaoMaiV2SmokeRunner.cpp
    tests/LegacyExamplesSmokeRunner.h
    tests/LegacyExamplesSmokeRunner.cpp
    tests/FpsBenchmarkRunner.h
    tests/FpsBenchmarkRunner.cpp
    src/Foundation/Chrome/Win32/TaskbarRelaunch.h
    src/Foundation/Chrome/Win32/TaskbarRelaunch.cpp
    src/main.cpp
    ${MX_APP_RC_SOURCES}
    resources/motion/MotionResources.qrc
)
set_target_properties(MxMotion PROPERTIES
    OUTPUT_NAME "MxMotion"
    AUTOMOC ON
    AUTORCC ON
    ENABLE_EXPORTS ON
    INSTALL_RPATH "$ORIGIN:$ORIGIN/../lib"
    BUILD_WITH_INSTALL_RPATH OFF
)
target_compile_definitions(MxMotion PRIVATE
    "MX_APP_AUMID=L\"Hnmx.MxSim.MxMotion\""
    "MX_APP_DISPLAY_NAME=L\"MxSim-MxMotion\""
)
if(MSVC)
    target_link_options(MxMotion PRIVATE /SUBSYSTEM:WINDOWS,6.00)
endif()

add_library(MxExt_MotionNext SHARED
    src/PluginBridge/MxExtMotionNextDll.cpp
)
if(MSVC)
    target_link_options(MxExt_MotionNext PRIVATE /SUBSYSTEM:WINDOWS,6.00)
endif()

# Pure static /MT Win7/Win10/Win11 MotionLauncher.exe (strips :Zone.Identifier MotW, maps non-ASCII paths, auto-creates runtime dirs)
add_executable(MotionLauncher WIN32
    Launcher/main.cpp
    ${MX_LAUNCHER_RC_SOURCES}
)
set_target_properties(MotionLauncher PROPERTIES
    OUTPUT_NAME "MotionLauncher"
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}"
)
target_include_directories(MotionLauncher PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Launcher")
if(MSVC)
    target_compile_options(MotionLauncher PRIVATE /utf-8 /EHsc /O2)
    target_link_options(MotionLauncher PRIVATE /ENTRY:mainCRTStartup /SUBSYSTEM:WINDOWS,6.00)
    target_link_libraries(MotionLauncher PRIVATE shell32 user32)
else()
    target_compile_options(MotionLauncher PRIVATE -O2)
    target_link_libraries(MotionLauncher PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
endif()

add_custom_command(TARGET MotionLauncher POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/Config"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/Launcher/Config/MxMotionDist/launcher.config"
        "${CMAKE_BINARY_DIR}/Config/launcher.config"
    COMMENT "Staging Config/launcher.config into build root for direct MotionLauncher execution"
    VERBATIM
)

# Keep legacy MxStudio alias target so existing scripts/muscle memory still build MxMotion + MotionLauncher
add_custom_target(MxStudio DEPENDS MxMotion MotionLauncher)

add_dependencies(MxMotion mx_main_rcc MxExt_MotionNext MotionLauncher)
target_include_directories(MxMotion PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Foundation/Chrome/Win32"
)
target_link_libraries(MxMotion PRIVATE
    MxMotionCore
    MxRenderBgfx
    MxMeshKernel
    MxSketch
    MxGcsSolver
    MxGeoKernel
    MxFoundation
    Qt5::Network
    Threads::Threads
)
if(WIN32)
    target_link_libraries(MxMotion PRIVATE
        dbghelp
        propsys
        shell32
        shlwapi
        psapi
        winhttp
        ws2_32
    )
else()
    target_link_libraries(MxMotion PRIVATE ${CMAKE_DL_LIBS})
endif()

if(WIN32)
    # Deploy Open-Source Runtime DLLs (Qt5, QtADS, OCCT 7.9.1, Win7-patched oneTBB, FreeType, MSVC CRT — ZERO Rebuild* or GPL DLLs!)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
    set(CMAKE_INSTALL_OPENMP_LIBRARIES TRUE)
    include(InstallRequiredSystemLibraries)
    set(MX_FILTERED_MSVC_CRT_LIBS "")
    foreach(_crt_dll IN LISTS CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
        get_filename_component(_crt_name "${_crt_dll}" NAME)
        string(TOLOWER "${_crt_name}" _crt_lower)
        if(NOT _crt_lower STREQUAL "vccorlib140.dll" AND NOT _crt_lower STREQUAL "vcamp140.dll")
            list(APPEND MX_FILTERED_MSVC_CRT_LIBS "${_crt_dll}")
        endif()
    endforeach()

    set(MX_VISTA_STYLE_DLL "")
    if(EXISTS "${MX_QT_ROOT}/plugins/styles/qwindowsvistastyle.dll")
        set(MX_VISTA_STYLE_DLL "${MX_QT_ROOT}/plugins/styles/qwindowsvistastyle.dll")
    endif()

    set(MX_WIN7_TBB_OUT "${CMAKE_CURRENT_SOURCE_DIR}/tools/win7_tbb_shim/out")
    add_custom_command(TARGET MxMotion POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E rm -f "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/RobustPredicates.dll"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/platforms"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/imageformats"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/styles"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:Qt5::Core>"
            "$<TARGET_FILE:Qt5::Gui>"
            "$<TARGET_FILE:Qt5::Widgets>"
            "$<TARGET_FILE:Qt5::Svg>"
            "$<TARGET_FILE:Qt5::PrintSupport>"
            "$<TARGET_FILE:Qt5::Network>"
            "${MX_QTADS_ROOT}/bin/qtadvanceddocking.dll"
            "${MX_MOTIONENGINE_DIR}/bin/motionengine.dll"
            "${MX_MOTIONENGINE_DIR}/bin/MotionEngine_modal.dll"
            ${MX_FILTERED_MSVC_CRT_LIBS}
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE_DIR:Qt5::Core>/../plugins/platforms/qwindows.dll"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/platforms/"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE_DIR:Qt5::Core>/../plugins/imageformats/qsvg.dll"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/imageformats/"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
            "${MX_OCCT_ROOT}/bin"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
            "${MX_TBB_ROOT}/bin"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${MX_WIN7_TBB_OUT}/tbb12.dll"
            "${MX_WIN7_TBB_OUT}/tbb_k32.dll"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
            "${MX_FT_ROOT}/bin"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/fonts/SourceHanSansSC-Normal.otf"
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/fonts/SourceHanSansSC-Regular.otf"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/"
        COMMENT "Staging open-source runtime DLLs and bundled SourceHanSansSC fonts into build/bin"
        VERBATIM
    )
    if(MX_VISTA_STYLE_DLL)
        add_custom_command(TARGET MxMotion POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${MX_VISTA_STYLE_DLL}"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/styles/"
            VERBATIM
        )
    endif()
elseif(UNIX)
    add_custom_command(TARGET MxMotion POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/fonts/SourceHanSansSC-Normal.otf"
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/fonts/SourceHanSansSC-Regular.otf"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/"
        COMMENT "Staging bundled SIL-OFL SourceHanSansSC fonts into Linux build/bin"
        VERBATIM
    )
endif()

include(CTest)
enable_testing()
add_test(
    NAME m0_next_arch_smoke
    COMMAND MxMotion --m0-smoke "${CMAKE_BINARY_DIR}/m0_smoke_out"
)
set_tests_properties(m0_next_arch_smoke PROPERTIES LABELS "desktop;m0")

add_test(
    NAME m1_m2_modeling_sketch_smoke
    COMMAND MxMotion --m1-m2-smoke "${CMAKE_BINARY_DIR}/m1_m2_smoke_out"
)
set_tests_properties(m1_m2_modeling_sketch_smoke PROPERTIES LABELS "desktop;m1;m2")

add_test(
    NAME m3_self_meshing_smoke
    COMMAND MxMotion --m3-mesh-smoke "${CMAKE_BINARY_DIR}/m3_mesh_smoke_out"
)
set_tests_properties(m3_self_meshing_smoke PROPERTIES LABELS "desktop;m3")

add_test(
    NAME m4_multibody_post_unification_smoke
    COMMAND MxMotion --m4-motion-smoke "${CMAKE_BINARY_DIR}/m4_motion_smoke_out"
)
set_tests_properties(m4_multibody_post_unification_smoke PROPERTIES LABELS "desktop;m4")

add_test(
    NAME m5_motion_full_parity_smoke
    COMMAND MxMotion --m5-motion-parity-smoke "${CMAKE_BINARY_DIR}/m5_motion_parity_out"
)
set_tests_properties(m5_motion_full_parity_smoke PROPERTIES LABELS "desktop;m5")

add_test(
    NAME xiaomai_v2_agent_smoke
    COMMAND MxMotion --xiaomai-v2-smoke "${CMAKE_BINARY_DIR}/xiaomai_v2_smoke_out"
)
set_tests_properties(xiaomai_v2_agent_smoke PROPERTIES LABELS "desktop;xiaomai")

add_test(
    NAME legacy_mxmotion_all_examples_smoke
    COMMAND MxMotion --legacy-examples-smoke "${CMAKE_BINARY_DIR}/legacy_examples_out"
)
set_tests_properties(legacy_mxmotion_all_examples_smoke PROPERTIES LABELS "desktop;legacy" TIMEOUT 900)
