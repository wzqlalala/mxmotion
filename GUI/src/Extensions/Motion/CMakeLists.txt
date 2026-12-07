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
elseif(EXISTS "${_MOTION_ENGINE_WS_BUILD}/lib/motionengine.lib")
    if(EXISTS "${_MOTION_ENGINE_EMBED_DIR}/include")
        set(MX_MOTIONENGINE_INCLUDE_DIRS "${_MOTION_ENGINE_EMBED_DIR}/include")
    elseif(EXISTS "${_MOTION_REPO_SUBMOD_SRC}")
        set(MX_MOTIONENGINE_INCLUDE_DIRS "${_MOTION_REPO_SUBMOD_SRC}" "${_MOTION_ENGINE_WS_BUILD}")
    else()
        set(MX_MOTIONENGINE_INCLUDE_DIRS "${_MOTION_ENGINE_WS_SRC}" "${_MOTION_ENGINE_WS_BUILD}")
    endif()
    set(MX_MOTIONENGINE_LIB          "${_MOTION_ENGINE_WS_BUILD}/lib/motionengine.lib")
    set(MX_MOTIONENGINE_MODAL_LIB    "${_MOTION_ENGINE_WS_BUILD}/lib/MotionEngine_modal.lib")
    set(MX_MOTIONENGINE_DLL          "${_MOTION_ENGINE_WS_BUILD}/bin/motionengine.dll")
    set(MX_MOTIONENGINE_MODAL_DLL    "${_MOTION_ENGINE_WS_BUILD}/bin/MotionEngine_modal.dll")
elseif(EXISTS "${_MOTION_REPO_WS_BUILD}/lib/motionengine.lib")
    if(EXISTS "${_MOTION_ENGINE_EMBED_DIR}/include")
        set(MX_MOTIONENGINE_INCLUDE_DIRS "${_MOTION_ENGINE_EMBED_DIR}/include")
    else()
        set(MX_MOTIONENGINE_INCLUDE_DIRS "${_MOTION_REPO_SUBMOD_SRC}" "${_MOTION_REPO_WS_BUILD}")
    endif()
    set(MX_MOTIONENGINE_LIB          "${_MOTION_REPO_WS_BUILD}/lib/motionengine.lib")
    set(MX_MOTIONENGINE_MODAL_LIB    "${_MOTION_REPO_WS_BUILD}/lib/MotionEngine_modal.lib")
    set(MX_MOTIONENGINE_DLL          "${_MOTION_REPO_WS_BUILD}/bin/motionengine.dll")
    set(MX_MOTIONENGINE_MODAL_DLL    "${_MOTION_REPO_WS_BUILD}/bin/MotionEngine_modal.dll")
else()
    message(FATAL_ERROR "MxExt_Motion: 未找到 motionengine.lib，请将 MotionEngine 目录置于 src/Extensions/Motion/MotionEngine 下。")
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
    "${CMAKE_CURRENT_SOURCE_DIR}/Engine/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/Engine/*.cpp"
)
file(GLOB _EXT_UI_SRC CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/Panels/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/Panels/*.cpp"
)

add_library(MxExt_Motion SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/MotionResources.qrc"
    ${_EXT_ROOT_SRC}
    ${_EXT_DATA_SRC}
    ${_EXT_ENGINE_SRC}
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
    "${CMAKE_CURRENT_SOURCE_DIR}/Data"
    "${CMAKE_CURRENT_SOURCE_DIR}/Data/MechMotionData"
    "${CMAKE_CURRENT_SOURCE_DIR}/Engine"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/Panels"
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
list(GET MX_MOTIONENGINE_INCLUDE_DIRS 0 _MX_ME_INC_PRIMARY)
set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/Engine/NativeMotionSolver.cpp"
    PROPERTIES INCLUDE_DIRECTORIES
    "${_MX_ME_INC_PRIMARY}/motion/third_party/HACD;${_MX_ME_INC_PRIMARY}/motion/third_party/HACDv2"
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
