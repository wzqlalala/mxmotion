#-----------------------------------------------------------------------------
# 引入Mesh基础模块
#-----------------------------------------------------------------------------

#防止重复引入
if(Mesh_ALREADY_INCLUDED)
	return()
endif()
set(Mesh_ALREADY_INCLUDED 1)

#设置路径
set(Mesh_Dir "${CMAKE_SOURCE_DIR}/../../../Basic/RebuildMesh/install")

set(Mesh_INC_DIR "${Mesh_Dir}/include")
set(Mesh_BIN_DIR "${Mesh_Dir}/bin")
set(Mesh_LIB_DIR "${Mesh_Dir}/lib")

	
# 本列表只含 RebuildMesh install 树实际产出的库（MeshEngine / MeshGUIData）。
# 不再列入的库名及原因：
# - MeshLib：RebuildMesh 早已删除该库（install/lib 无 MeshLib.lib）。
# - MeSurfaceWrap：MeGrid dev 已将该模块重组为 MeSurfaceProcess / MeReMesh / MeMeshModel 等，不再产出同名库。
# - MeMeshProcess：属 MeGrid，其库位于 Basic/MeGrid/install/lib/（MeGrid 已拆为独立模块，
#   FetchContent 时代随 RebuildMesh install 一并装出的行为不复存在）。GUI 经根 CMakeLists 的
#   MeGrid::MePolyGen 接口叠加 + 各处直接链接 MeGrid::MeMeshProcess 获得。
list(APPEND MeshDespLibs MeshEngine MeshGUIData)


if(WIN32)
foreach(_library ${MeshDespLibs})
	add_library(${_library} SHARED IMPORTED)
	set_property(TARGET ${_library} PROPERTY INTERFACE_INCLUDE_DIRECTORIES ${Mesh_INC_DIR})
	set_property(TARGET ${_library} APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
	
	set_target_properties(${_library} PROPERTIES
	IMPORTED_IMPLIB_RELEASE "${Mesh_LIB_DIR}/${_library}.lib"
	IMPORTED_LOCATION_RELEASE "${Mesh_BIN_DIR}/${_library}.dll"
	IMPORTED_IMPLIB_DEBUG "${Mesh_LIB_DIR}/${_library}d.lib"
	IMPORTED_LOCATION_DEBUG "${Mesh_BIN_DIR}/${_library}d.dll"
)
endforeach()
else()
foreach(_library ${MeshDespLibs})
	add_library(${_library} SHARED IMPORTED)
	set_property(TARGET ${_library} PROPERTY INTERFACE_INCLUDE_DIRECTORIES ${Mesh_INC_DIR})
	set_property(TARGET ${_library} APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
	
	set_target_properties(${_library} PROPERTIES
	IMPORTED_IMPLIB_RELEASE "${Mesh_LIB_DIR}/lib${_library}.so"
	IMPORTED_LOCATION_RELEASE "${Mesh_LIB_DIR}/lib${_library}.so"
	IMPORTED_IMPLIB_DEBUG "${Mesh_LIB_DIR}/lib${_library}d.so"
	IMPORTED_LOCATION_DEBUG "${Mesh_LIB_DIR}/lib${_library}d.so"
	LINK_FLAGS "-Wl,-rpath,${Mesh_LIB_DIR}/"
)
endforeach()
endif()
