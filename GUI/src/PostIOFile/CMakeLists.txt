#-----------------------------------------------------------------------------
# 头文件搜索路径
#-----------------------------------------------------------------------------
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../PostCommon)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../PreData)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../APIServer)

#-----------------------------------------------------------------------------
# 自动添加include目录
#-----------------------------------------------------------------------------
set(CMAKE_INCLUDE_CURRENT_DIR ON)

#-----------------------------------------------------------------------------
# 源码扫描
file(GLOB _header "*.h")
file(GLOB _source "*.cpp")
file(GLOB _mxdb_reader_header "MxdbReader/*.h")
file(GLOB _mxdb_reader_source "MxdbReader/*.cpp")
file(GLOB _mxdb_reader_test "MxdbReader/test_*.cpp")
list(REMOVE_ITEM _mxdb_reader_source ${_mxdb_reader_test})

# Altair Generic ASCII 读写 + HvTrans/HyperView 作业 + Altair 导入线程（子目录）
file(GLOB _altair_source "AltairResultIO/*.cpp")
file(GLOB _altair_header "AltairResultIO/*.h")
list(APPEND _source ${_altair_source})
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/AltairResultIO)

# 商软五格式原生读取（NativeReadersIO，2026-11 native 重启）：导入线程走
# corpus 会话登记形态（mIONativeFile：read_result 工作线程→PostSourceBridge
# 商软桥→三登记），值面经 q/帧表消费。vtk 读取链仍断供（W3/W4 恢复点）。
file(GLOB _native_source "NativeReadersIO/*.cpp")
file(GLOB _native_header "NativeReadersIO/*.h")
file(GLOB _native_test "NativeReadersIO/test_*.cpp")
list(REMOVE_ITEM _native_source ${_native_test})
list(APPEND _source ${_native_source})
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/NativeReadersIO)

# 条件编译 MxdbReader 测试
if(MXDB_READER_ENABLE_TEST)
    # X1 1d-D: link face = mIMxdbFile1.h header closure.
    # smoke coverage stays with MxdbShadowDriver (T8 session + T3b value pin).
    # 影子接线驱动（W1-T5 验收）：MXPOST_SOURCE=shadow 下经 mIMxdbFile1 完整导入一次
    # 真实语料，验证 GUI 编排内影子双译+对账报告端到端链路（T6 性能/T7 三分支同步复用）。
    # 链接面同 MxdbThreadVerify（mIMxdbFile1.h 的头闭合）。
    add_executable(MxdbShadowDriver
        MxdbReader/test_mxdb_shadow_driver.cpp
    )
    target_include_directories(MxdbShadowDriver PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/MxdbReader
        ${Render_INC_DIR}      # mIMxdbFile1.h 含 tsl/robin_set.h（tsl/ 头在 Render include 树）
        ${ModelData_INC_DIR}   # mIMxdbFile1.h 含 mModelData.h（跨分支分叉：Mech 模块名为
                               # Mech* 前缀系无 ModelData 子模块，接口包含不传递，显式补）
    )
    target_link_libraries(MxdbShadowDriver PRIVATE
        Qt5::Core
        Qt5::Gui
        Qt5::Widgets
        PostIOFile
        PostData
        MxFunctions
        MxdbReaderCore
        ${CurrentModel}PreData
    )
    # ModelData 目标存在才链（Mech 检出无此子模块，裸名链接致 LNK1104；三分支同构）
    if(TARGET ModelData)
        target_link_libraries(MxdbShadowDriver PRIVATE ModelData)
    endif()
    add_dependencies(MxdbShadowDriver PostIOFile)

    #---- 收编进 ctest（需根目录 MxSim_ENABLE_TESTS=ON 提供 enable_testing）----
    if(MxSim_ENABLE_TESTS)
        # X1 1d-D: verify ctest registration removed with target
        # 2026-11 native 重启：NativeImportTest 移至 tests/PostWindow 基建
        #（add_postwindow_test：与既有测试同型导入表/同套 conan 运行环境注入）
    endif()
endif()


#-----------------------------------------------------------------------------
# 添加动态库目标
#-----------------------------------------------------------------------------
add_library(PostIOFile
	${_header}
	${_source}
	${_altair_header}
	${_native_header}
	${_mxdb_reader_header}
	${_mxdb_reader_source}
)

#-----------------------------------------------------------------------------
# MxdbReader 核心库链接
# MxdbReaderCore 已是独立基础库，通过 find_package 引入；
# 其 include 路径由 IMPORTED target 自动传播。
#-----------------------------------------------------------------------------
target_link_libraries(PostIOFile PUBLIC MxdbReaderCore)
target_link_libraries(PostIOFile PUBLIC ucp::ucp)   # 云图-过滤 导出STL（UnstructureCellPost 等值面拼接，header-only）
# X1 1d-D：链接换 PostBridge——搬运层 PostBridgeProjector（MxProjector 影子
# 比对）已随投影层退役不再被消费；本目标现用 PostBridge/ 头（PostCorpus/
# PostCorpusQuery/PostSetStore/MxPostTranslate，符号与包含根同库），传递依赖
# MxPostStruct/MxdbReaderCore 经其接口集传播
target_link_libraries(PostIOFile PRIVATE PostBridge)
# 2026-11 native 重启：商软导入编排直链 MxNativeReaders（桥公共头 include
# native_readers/*.hpp；zlib 随 FindMxNativeReaders 闸门传递）
target_link_libraries(PostIOFile PRIVATE MxNativeReaders)

#-----------------------------------------------------------------------------
# 添加接口声明宏
#-----------------------------------------------------------------------------
target_compile_definitions(PostIOFile PRIVATE "MIOFILE_LIB")

list(APPEND _depend_library PostCommon ${CurrentModel}PreData APIServer)
list(APPEND _runtimes_libraries
	Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network MxFunctions ModelData PostData MxRenderLib MeshPanelData
    GeoNeutralData EventDispatcher GeoServer GeoAdapter GeoEngineData
)

#-----------------------------------------------------------------------------
# 链接依赖库
#-----------------------------------------------------------------------------
# 注意：本模块源码不直接使用 OCC，但历史上经其它模块公共头的内联实现
# （缝合/增量分配器闭包）在链接期需要 OCC 库；【OCC摘除·S10/P0-1】头网根除后已摘除。
target_link_libraries(PostIOFile PRIVATE
	${_runtimes_libraries}
	${_depend_library}
	#【后端可切换·P0-6 甄别修正】非死链（同上：导出头网内联闭包）
	#【OCC摘除·S10/P0-1】头网已根除（GeoEngineData pimpl 化），链接摘除
	#${OpenCASCADE_LIBRARIES}
)
if(MSVC)
	set(CMAKE_CXX_FLAGS_DEBUG "/MD /Zi /Ob0 /Od /RTC1")
endif(MSVC)

#-----------------------------------------------------------------------------
# 添加依赖关系
#-----------------------------------------------------------------------------
add_dependencies(PostIOFile ${_depend_library})

#-----------------------------------------------------------------------------
# 查找编译器OpenMP支持
#-----------------------------------------------------------------------------
# 在Release/Debug/RelWithDebInfo解决方案模式下启用OpenMP支持
find_package(OpenMP REQUIRED)
target_compile_options(PostIOFile PRIVATE $<$<CONFIG:Release>:${OpenMP_CXX_FLAGS}>)
target_link_libraries(PostIOFile PRIVATE $<$<CONFIG:Release>:OpenMP::OpenMP_CXX>)
target_compile_options(PostIOFile PRIVATE $<$<CONFIG:Debug>:${OpenMP_CXX_FLAGS}>)
target_link_libraries(PostIOFile PRIVATE $<$<CONFIG:Debug>:OpenMP::OpenMP_CXX>)
target_compile_options(PostIOFile PRIVATE $<$<CONFIG:RelWithDebInfo>:${OpenMP_CXX_FLAGS}>)
target_link_libraries(PostIOFile PRIVATE $<$<CONFIG:RelWithDebInfo>:OpenMP::OpenMP_CXX>)

#-----------------------------------------------------------------------------
# 添加运行时依赖关系
#-----------------------------------------------------------------------------
set(MxGeo_PostIOFile_Runtimes_Libraries ${_runtimes_libraries} PARENT_SCOPE)

#-----------------------------------------------------------------------------
# 安装头文件
#-----------------------------------------------------------------------------
install(
	FILES ${_header}
	DESTINATION ${INSTALL_INCDIR}			#将头文件安装到install/include目录
)

# Altair 子目录头保持相对布局安装（外部以 #include "AltairResultIO/xxx.h" 引用）
install(
	FILES ${_altair_header}
	DESTINATION ${INSTALL_INCDIR}/AltairResultIO
)

# NativeReadersIO 头同款相对布局安装（外部以 #include "NativeReadersIO/xxx.h" 引用）
install(
	FILES ${_native_header}
	DESTINATION ${INSTALL_INCDIR}/NativeReadersIO
)
