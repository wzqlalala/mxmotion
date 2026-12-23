#-----------------------------------------------------------------------------
# MxExt_Motion — 多体动力学与机电液多物理场扩展插件（零侵入挂载于通用 RebuildGUI 底座）
#
# 自动被 src/CMakeLists.txt 扫描发现（Extensions/Motion -> MxExt_Motion），
# 运行期由 MechCommon::loadWorkbenchExtensions() 动态加载并调用 mxRegisterWorkbenchExtension()。
#-----------------------------------------------------------------------------

find_package(Qt5 CONFIG COMPONENTS Core Gui Widgets Svg PrintSupport Concurrent OpenGL REQUIRED)

set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# 定位预编译或随包携带的 MotionEngine（优先插件内嵌 MotionEngine 目录，其次本地开发工作区路径）
set(_MOTION_ENGINE_EMBED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/MotionEngine")
set(_MOTION_ENGINE_WS_BUILD  "${CMAKE_SOURCE_DIR}/../../../build-motionengine")
set(_MOTION_ENGINE_WS_SRC    "${CMAKE_SOURCE_DIR}/../../../../motionengine/src")
set(_MOTION_REPO_ROOT        "${CMAKE_CURRENT_SOURCE_DIR}/../../../..")
set(_MOTION_REPO_WS_BUILD    "${_MOTION_REPO_ROOT}/.local/base-ws-20261127/build-motionengine")
set(_MOTION_REPO_SUBMOD_SRC  "${_MOTION_REPO_ROOT}/motionengine/src")

if(EXISTS "${_MOTION_ENGINE_EMBED_DIR}/lib/motionengine.lib")
    set(MX_MOTIONENGINE_INCLUDE_DIRS "${_MOTION_ENGINE_EMBED_DIR}/include")
    set(MX_MOTIONENGINE_LIB          "${_MOTION_ENGINE_EMBED_DIR}/lib/motionengine.lib")
    set(MX_MOTIONENGINE_MODAL_LIB    "${_MOTION_ENGINE_EMBED_DIR}/lib/MotionEngine_modal.lib")
    set(MX_MOTIONENGINE_DLL          "${_MOTION_ENGINE_EMBED_DIR}/bin/motionengine.dll")
    set(MX_MOTIONENGINE_MODAL_DLL    "${_MOTION_ENGINE_EMBED_DIR}/bin/MotionEngine_modal.dll")
elseif(EXISTS "${_MOTION_ENGINE_WS_BUILD}/lib/motionengine.lib" OR
       EXISTS "${_MOTION_REPO_WS_BUILD}/lib/motionengine.lib")
    set(_engine_build "${_MOTION_ENGINE_WS_BUILD}")
    if(NOT EXISTS "${_engine_build}/lib/motionengine.lib")
        set(_engine_build "${_MOTION_REPO_WS_BUILD}")
    endif()
    # 从工作区链接时，优先使用这份库的源码头文件和构建生成的 Config.h。
    # 仅有预编译文件的旧工作区仍沿用随包头文件。
    if(EXISTS "${_engine_build}/CMakeCache.txt")
        load_cache("${_engine_build}" READ_WITH_PREFIX _mx_built_ CMAKE_HOME_DIRECTORY EIGEN3_INCLUDE_DIR)
    endif()
    if(EXISTS "${_mx_built_CMAKE_HOME_DIRECTORY}/src/motion/physics/System.h"
       AND EXISTS "${_engine_build}/motion/Config.h")
        set(MX_MOTIONENGINE_INCLUDE_DIRS "${_mx_built_CMAKE_HOME_DIRECTORY}/src" "${_engine_build}")
        if(EXISTS "${_mx_built_EIGEN3_INCLUDE_DIR}/Eigen/Core")
            list(APPEND MX_MOTIONENGINE_INCLUDE_DIRS "${_mx_built_EIGEN3_INCLUDE_DIR}")
        endif()
    elseif(EXISTS "${_MOTION_ENGINE_EMBED_DIR}/include")
        set(MX_MOTIONENGINE_INCLUDE_DIRS "${_MOTION_ENGINE_EMBED_DIR}/include")
    elseif(EXISTS "${_MOTION_REPO_SUBMOD_SRC}")
        set(MX_MOTIONENGINE_INCLUDE_DIRS "${_MOTION_REPO_SUBMOD_SRC}" "${_engine_build}")
    else()
        set(MX_MOTIONENGINE_INCLUDE_DIRS "${_MOTION_ENGINE_WS_SRC}" "${_engine_build}")
    endif()
    set(MX_MOTIONENGINE_LIB          "${_engine_build}/lib/motionengine.lib")
    set(MX_MOTIONENGINE_MODAL_LIB    "${_engine_build}/lib/MotionEngine_modal.lib")
    set(MX_MOTIONENGINE_DLL          "${_engine_build}/bin/motionengine.dll")
    set(MX_MOTIONENGINE_MODAL_DLL    "${_engine_build}/bin/MotionEngine_modal.dll")
else()
    message(FATAL_ERROR "MxExt_Motion: 未找到 motionengine.lib，请将 MotionEngine 目录置于 src/Extensions/Motion/MotionEngine 下。")
endif()

# 仅对已核实的预编译版本补充连接元件的阻尼历史项，升级求解器时避免重复叠加。
if(EXISTS "${MX_MOTIONENGINE_DLL}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${MX_MOTIONENGINE_DLL}")
    file(SHA256 "${MX_MOTIONENGINE_DLL}" _MX_ENGINE_SHA256)
    if(_MX_ENGINE_SHA256 STREQUAL "393650141894c598c9cd1201938023847ee05cc39c2bbfc94172b2a1e5900a41")
        set_property(SOURCE Engine/NativeMotionSolver.cpp APPEND PROPERTY COMPILE_DEFINITIONS
            MX_COMPENSATE_IMPLICIT_LINK_DAMPING=1)
    endif()
endif()

# 第三方 Eigen3 头文件目录（随包或工作区 Conan 目录自动识别）
set(_EIGEN_CANDIDATES
    "${_MOTION_ENGINE_EMBED_DIR}/include/eigen3"
    "${CMAKE_SOURCE_DIR}/../../../ThirdLib/conan_install/include/eigen3"
    "${CMAKE_SOURCE_DIR}/../../../ThirdLib/conan_install/include"
    "${_MOTION_REPO_ROOT}/.local/base-ws-20261127/ThirdLib/conan_install/include/eigen3"
    "${_MOTION_REPO_ROOT}/.local/base-ws-20261127/ThirdLib/conan_install/include"
)
set(MX_EIGEN_INCLUDES "")
foreach(_cand ${_EIGEN_CANDIDATES})
    if(EXISTS "${_cand}")
        list(APPEND MX_EIGEN_INCLUDES "${_cand}")
    endif()
endforeach()

file(GLOB _EXT_ROOT_SRC CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)
file(GLOB _EXT_DATA_SRC CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Data/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/Data/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Data/MechMotionData/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/Data/MechMotionData/*.cpp"
)
file(GLOB _EXT_ENGINE_SRC CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Import/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/Import/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Engine/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/Engine/*.cpp"
)
file(GLOB _EXT_UI_SRC CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/Panels/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/Panels/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/XiaoMai/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/XiaoMai/*.cpp"
)

# 19.44 在拾取面板的 Qt 回调中反复展开内联代码。只限制这些文件的展开，保持几何和求解内核优化。
if(MSVC AND MSVC_VERSION EQUAL 1944)
    set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialPlacementPanel.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialMatePanel.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialCablePanelChecks.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialAircraftChecks.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialAircraftMount.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialAircraftPanel.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialAircraftResults.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialAircraftSystemsPanel.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialAircraftSystemsRig.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialAircraftSystemsResults.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialAircraftSystemsChecks.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/Advanced/TrialVehiclePickers.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/MotionExeSelfTest.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/MotionFullQaSuite.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/UI/Panels/mMotionJointPanel.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/UI/Panels/mMotionCurvePanel.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/UI/MotionExtendedPanels.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/UI/MotionCableEditors.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/UI/MotionCustomForce.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/UI/MotionMeasurementEdit.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/UI/Panels/mMotionAnimationPanel.cpp"
        APPEND PROPERTY COMPILE_OPTIONS "/Ob0")
endif()

add_library(MxExt_Motion SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/MotionResources.qrc"
    ${_EXT_ROOT_SRC}
    ${_EXT_DATA_SRC}
    ${_EXT_ENGINE_SRC}
    "${_MOTION_ENGINE_EMBED_DIR}/include/motion/physics/FlexibleContact.cpp"
    ${_EXT_UI_SRC}
)

target_compile_features(MxExt_Motion PRIVATE cxx_std_17)

if(MSVC)
    target_compile_options(MxExt_Motion PRIVATE /utf-8 /bigobj /Zc:__cplusplus)
endif()

target_compile_definitions(MxExt_Motion PRIVATE
    MX_EXT_MOTION_LIB
    MX_HAS_BODY_DRIVES=1
    MXGEOCOMMAND_LOCAL=1
    NOMINMAX
    _USE_MATH_DEFINES
)

target_include_directories(MxExt_Motion PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Advanced"
    "${CMAKE_CURRENT_SOURCE_DIR}/MeasurementSdk"
    "${CMAKE_CURRENT_SOURCE_DIR}/Data"
    "${CMAKE_CURRENT_SOURCE_DIR}/Data/MechMotionData"
    "${CMAKE_CURRENT_SOURCE_DIR}/Engine"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/Panels"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/XiaoMai"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../CommonWidgets"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../GUIFoundation"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../PreData"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../IOFile"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../MainWindow"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../PostCommon"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../PostCurve"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../PostWindow"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../PluginManager"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../APIServer"
    ${MX_MOTIONENGINE_INCLUDE_DIRS}
    ${MX_EIGEN_INCLUDES}
)

set(_EXT_DEPEND_TARGETS
    ${CurrentModel}Common
    CommonWidgets
    GUIFoundation
    ${CurrentModel}PreData
    ${CurrentModel}IOFile
    ${CurrentModel}MainWindow
    PostCommon
    PostCurve
    PostWindow
)

target_link_libraries(MxExt_Motion PRIVATE
    ${_EXT_DEPEND_TARGETS}
    "${MX_MOTIONENGINE_LIB}"
    "${MX_MOTIONENGINE_MODAL_LIB}"
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::Svg
    Qt5::PrintSupport
    Qt5::Concurrent
    Qt5::OpenGL
    MxFunctions
    PlotView
    Qwt
    ModelData
    AssemblyData
    MaterialData
    MeshData
    SetData
    CoordinateData
    FunctionData
    CaseData
    PropertyData
    SectionShapeData
    ElementData
    ConnectorData
    CommonData
    ContactData
    MapRelation
    MxRenderLib
    LayoutSystem
    MXGeoManager
    MXGeoData
    MeshGeoData
    MeshEngine
    MeshGUIData
    GeoNeutralData
    EventDispatcher
    GeoServer
    GeoAdapter
    GeoEngineData
)

if(WIN32)
    target_link_libraries(MxExt_Motion PRIVATE winhttp)
endif()

add_dependencies(MxExt_Motion ${_EXT_DEPEND_TARGETS})

# 构建完成后自动将求解器核心动态库同步拷贝至插件输出目录，开箱即跑
foreach(_dll "${MX_MOTIONENGINE_DLL}" "${MX_MOTIONENGINE_MODAL_DLL}")
    if(EXISTS "${_dll}")
        add_custom_command(TARGET MxExt_Motion POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_dll}" "$<TARGET_FILE_DIR:MxExt_Motion>"
            COMMENT "Copying ${_dll} alongside MxExt_Motion"
        )
        install(FILES "${_dll}" DESTINATION ${INSTALL_BINDIR} COMPONENT bin)
    endif()
endforeach()

include("${CMAKE_CURRENT_SOURCE_DIR}/Advanced/Advanced.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/Advanced/Aircraft.cmake")
