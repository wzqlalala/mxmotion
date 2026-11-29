set(SOVERSION ${PROJECT_VERSION} ${PROJECT_VERSION_MAJOR} ${PROJECT_VERSION_MINOR} ${PROJECT_VERSION_PATCH})

#-----------------------------------------------------------------------------
# 所有项目
#-----------------------------------------------------------------------------
list(APPEND _libraries CommonWidgets GUIFoundation MainWindow Common IOFile PreData PostWindow PostCommon PostIOFile PostCurve APIServer)
list(APPEND _libraries1 ${CurrentModel}Common CommonWidgets GUIFoundation ${CurrentModel}MainWindow ${CurrentModel}IOFile ${CurrentModel}PreData PostWindow PostCommon PostIOFile PostCurve APIServer)

# 自动扫描可选扩展模块（src/Extensions/<Name>/CMakeLists.txt，约定目标名 MxExt_<Name>）：
# 底座默认不含 Extensions 子目录时零影响；存在扩展模块时自动纳入构建与安装
set(_workbench_ext_subdirs "")
set(_workbench_ext_targets "")
file(GLOB _ext_candidates LIST_DIRECTORIES true "${CMAKE_CURRENT_SOURCE_DIR}/Extensions/*")
foreach(_ext_dir ${_ext_candidates})
	if(IS_DIRECTORY "${_ext_dir}" AND EXISTS "${_ext_dir}/CMakeLists.txt")
		get_filename_component(_ext_name "${_ext_dir}" NAME)
		list(APPEND _workbench_ext_subdirs "Extensions/${_ext_name}")
		list(APPEND _workbench_ext_targets "MxExt_${_ext_name}")
	endif()
endforeach()
set(MX_WORKBENCH_EXTENSION_TARGETS "${_workbench_ext_targets}" CACHE INTERNAL "Discovered workbench extension targets")

list(APPEND _libraries ${_workbench_ext_subdirs} ${CMAKE_PROJECT_NAME})
list(APPEND _libraries1 ${_workbench_ext_targets} ${CMAKE_PROJECT_NAME})
#-----------------------------------------------------------------------------
# 处理程序的RPATH
#-----------------------------------------------------------------------------
file(RELATIVE_PATH _rel ${CMAKE_INSTALL_PREFIX}/${INSTALL_BINDIR} ${CMAKE_INSTALL_PREFIX})

if(_APPLE_)
	set(_rpath "@loader_path/${_rel}")
else()
	set(_rpath "\$ORIGIN:\$ORIGIN/${_rel}")
endif()

file(TO_NATIVE_PATH "${_rpath}/${INSTALL_LIBDIR}" _lib_rpath)

list(APPEND MxPre_Runtimes_Libraries Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::WebSockets)
foreach(_library ${_libraries})
	
	add_subdirectory(${_library})
	
endforeach()
foreach(_library1 ${_libraries1})
	
	set_target_properties(${_library1}
		PROPERTIES 
			MACOSX_RPATH ON
			SKIP_BUILD_RPATH OFF
			BUILD_WITH_INSTALL_RPATH ON
			INSTALL_RPATH "${_lib_rpath}"
			INSTALL_RPATH_USE_LINK_PATH ON
			#POSITION_INDEPENDENT_CODE 1
			#OUTPUT_NAME $<LOWER_CASE:${_library}>
			#DEBUG_POSTFIX "_d"
			VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MAJOR}
			FOLDER Modules
	)

endforeach()

#-----------------------------------------------------------------------------
# 安装MxPre，定义项目的安装目录
#-----------------------------------------------------------------------------
install(
	TARGETS ${_libraries1}
	ARCHIVE DESTINATION ${INSTALL_LIBDIR} COMPONENT lib
	RUNTIME DESTINATION ${INSTALL_BINDIR} COMPONENT bin
)