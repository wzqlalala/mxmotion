#-----------------------------------------------------------------------------
# 引入 PostBridge 静态库（BasicData install 树）
#
# PostBridge（桥翻译层）在 PostSourceBridge 仓为 STATIC 目标（头文件无
# dllexport，不可产 DLL），经 BasicData install/lib 消费——与 FindMxdbReaderCore
# 的静态导入先例同构。传递依赖：
#   PostBridge          → MxPostStruct（独立仓静态库）+ MxdbReaderCore
#（X1 步骤 3：PostBridgeProjector 搬运层目标随旧桥退役删除）
# 调用顺序要求：本文件须在 find_package(Qt5/MxFunctions/MxdbReaderCore) 与
# find_package(BasicData)（提供 PostData 目标）之后引入。
#
# 注意：FindBasicData 的 src/* 目录名 glob 曾为 PostBridge 目录生成同名 SHARED
# 残缺目标（指向不存在的 PostBridge.dll）——已在 FindBasicData 排除该目录，
# 本文件的同名 STATIC 导入目标即最终形态。
#-----------------------------------------------------------------------------

# 防重复引入
if(POSTBRIDGE_ALREADY_INCLUDED)
	return()
endif()
set(POSTBRIDGE_ALREADY_INCLUDED 1)

# 设置路径（与 FindBasicData 同源：BasicData install 树）
get_filename_component(PostBridge_Dir "${CMAKE_SOURCE_DIR}/../../../Basic/RebuildBasicData/install" ABSOLUTE)

set(PostBridge_LIB_DIR "${PostBridge_Dir}/lib")
# 公共包含根：PostBridge/*.h、MxPostStruct/*.h 与 mPost* 头同在此根下
set(PostBridge_INC_DIR "${PostBridge_Dir}/include")

# MxPostStruct（独立仓静态库，不在 FindBasicData 的 src/* glob 内，此处一并建）
add_library(MxPostStructStatic STATIC IMPORTED)
set_property(TARGET MxPostStructStatic APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE DEBUG)
set_property(TARGET MxPostStructStatic PROPERTY INTERFACE_INCLUDE_DIRECTORIES "${PostBridge_INC_DIR}")

# PostBridge 主库（桥翻译：MxdbModelData → MxPostModel）
add_library(PostBridge STATIC IMPORTED)
set_property(TARGET PostBridge APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE DEBUG)
set_property(TARGET PostBridge PROPERTY INTERFACE_INCLUDE_DIRECTORIES "${PostBridge_INC_DIR}")
# MxdbReaderCore 目标由根 CMakeLists 的 find_package(MxdbReaderCore) 提供
#（包含路径 + MXDB_READER_CORE_STATIC 定义随其接口传播）
# 2026-11 native 重启：桥新增商软住户（NativeBridge/NativeValueSource，公共头
# include native_readers/*.hpp），MxNativeReaders 静态库与 zlib 随接口传递
#（含 zlib manifest 闸门——见 FindMxNativeReaders.cmake）。
include(FindMxNativeReaders)
set_property(TARGET PostBridge PROPERTY INTERFACE_LINK_LIBRARIES
	MxPostStructStatic MxdbReaderCore MxNativeReaders)

if(WIN32)
	set_target_properties(MxPostStructStatic PROPERTIES
		IMPORTED_LOCATION_RELEASE "${PostBridge_LIB_DIR}/MxPostStruct.lib"
		IMPORTED_LOCATION_DEBUG "${PostBridge_LIB_DIR}/MxPostStructd.lib"
	)
	set_target_properties(PostBridge PROPERTIES
		IMPORTED_LOCATION_RELEASE "${PostBridge_LIB_DIR}/PostBridge.lib"
		IMPORTED_LOCATION_DEBUG "${PostBridge_LIB_DIR}/PostBridged.lib"
	)
else()
	set_target_properties(MxPostStructStatic PROPERTIES
		IMPORTED_LOCATION_RELEASE "${PostBridge_LIB_DIR}/libMxPostStruct.a"
		IMPORTED_LOCATION_DEBUG "${PostBridge_LIB_DIR}/libMxPostStructd.a"
	)
	set_target_properties(PostBridge PROPERTIES
		IMPORTED_LOCATION_RELEASE "${PostBridge_LIB_DIR}/libPostBridge.a"
		IMPORTED_LOCATION_DEBUG "${PostBridge_LIB_DIR}/libPostBridged.a"
	)
endif()
