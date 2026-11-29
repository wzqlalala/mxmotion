#-----------------------------------------------------------------------------
# 头文件搜索路径
#-----------------------------------------------------------------------------
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../PluginManager)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../Common)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../GUIFoundation)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../IOFile)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../PreData)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../PostIOFile)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../PostCommon)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../PostCurve)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../APIServer)

#-----------------------------------------------------------------------------
# 自动添加include目录
#-----------------------------------------------------------------------------
set(CMAKE_INCLUDE_CURRENT_DIR ON)

#-----------------------------------------------------------------------------
# 添加资源文件
#-----------------------------------------------------------------------------
set(_qrc "${CMAKE_CURRENT_SOURCE_DIR}/../../resource/mMainWidgets.qrc")
qt5_add_resources(_resource ${_qrc})

#-----------------------------------------------------------------------------
# 源码扫描
#-----------------------------------------------------------------------------
file(GLOB _ui "*.ui")
file(GLOB _header "*.h")
file(GLOB _source "*.cpp")
qt5_wrap_ui(_interface ${_ui})

#-----------------------------------------------------------------------------
# 添加动态库目标
#-----------------------------------------------------------------------------
add_library(${CurrentModel}MainWindow
	${_resource}
	${_interface}
	${_header}
	${_source}
)


#（单独设置 C++17）
target_compile_features(${CurrentModel}MainWindow PRIVATE cxx_std_17)
# 或者用下面这种写法：
# set_target_properties(${CurrentModel}MainWindow PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)

#-----------------------------------------------------------------------------
# 添加接口声明宏
#-----------------------------------------------------------------------------
target_compile_definitions(${CurrentModel}MainWindow PRIVATE "MMAINWINDOW_LIB")
target_compile_definitions(${CurrentModel}MainWindow PRIVATE MXGEOCOMMAND_LOCAL=1)  #【OCC摘除·S9】直模头本地化（DLL 退役，类内 default 特殊成员内联）

list(APPEND _depend_library ${CurrentModel}Common ${CurrentModel}IOFile ${CurrentModel}PreData PostIOFile PostCommon PostCurve APIServer GUIFoundation CommonWidgets)
list(APPEND _runtimes_libraries
	Qt5::Core Qt5::Gui Qt5::Widgets  Qt5::Sql Qt5::Network Qt5::WebSockets Qt5::WebEngine Qt5::WebEngineWidgets MxFunctions PlotView
	ModelData Qwt AssemblyData MaterialData MeshData MxRenderLib LayoutSystem MXGeoManager Tasking SetData CoordinateData FunctionData CaseData PropertyData MapRelation ffmpeg  #【OCC摘除·S9】摘 MXGeoCommand（符号本地桩）与 MXGeoDataExchange（Tasking 中性模块替代）
	SectionShapeData MeshPanelData MapRelation MXGeoData MeshGeoData PostData ElementData MeshEngine MeshGUIData MeGrid::MeMeshProcess MeGrid::MeSurfaceProcess MeGrid::MeReMesh ConnectorData CommonData ContactData InteractionCore
    GeoNeutralData EventDispatcher GeoServer GeoAdapter GeoEngineData
)

if(CGMInterOP_FOUND)
	list(APPEND _runtimes_libraries ${CGMInterOP_LIBRARIES})
	if(TARGET CGMDataExchange)
		list(APPEND _runtimes_libraries CGMDataExchange)
	endif()
endif()

#-----------------------------------------------------------------------------
# 链接依赖库
#-----------------------------------------------------------------------------
target_link_libraries(${CurrentModel}MainWindow PRIVATE
	${_runtimes_libraries}
	${_depend_library}
	#${OpenCASCADE_LIBRARIES}  #【OCC摘除·S10/P0-1 终局3·实验】
    PchReader::PchReader
	PostBridge              # T3c：mTreeView 集合五族读换源 PostSetStore（静态库，
	                         # 经 PostIOFile 的 PRIVATE 链不传导符号，此处直链；与
	                         # PostWindow 目标同款处理）
)



#-----------------------------------------------------------------------------
# 添加依赖关系
#-----------------------------------------------------------------------------
add_dependencies(${CurrentModel}MainWindow ${_depend_library})

#-----------------------------------------------------------------------------
# 添加运行时依赖关系
#-----------------------------------------------------------------------------
list(APPEND MxPre_Runtimes_Libraries ${_runtimes_libraries})
set(MxPre_Runtimes_Libraries ${MxPre_Runtimes_Libraries} PARENT_SCOPE)

#-----------------------------------------------------------------------------
# 安装头文件
#-----------------------------------------------------------------------------
install(
        FILES ${_header}
        DESTINATION ${INSTALL_INCDIR}                        #将头文件安装到install/include目录
)