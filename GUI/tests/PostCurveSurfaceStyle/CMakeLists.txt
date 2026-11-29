# PostCurve 曲面外观三件（R57）模型层无头自测（纯控制台断言，退出码=失败数）
#
# 覆盖（R57"曲面颜色/不透明度/云图接活"模型与序列化对应条目）：
#   A 属性路由：kBandOpacity 默认 100/往返/越界钳 0..100（写侧）+
#     kColor/kContour/kContourVar 共用键在曲面节点往返 + 键按节点类型隔离
#     （Chart 节点不认曲面键）
#   B 序列化 V17 往返：快照版本 >=17；曲面曲线（plot3dType=2 网格+外观
#     全字段定制）save→restore 无损；重存字节级一致（幂等）
#   C V16 手构字节块兼容：无 V17 段的旧格式读入零影响（bandOpacity 缺省
#     100=完全不透明旧渲染口径），其余曲面字段正常读入
#   D V17 手构字节块越界钳制：bandOpacity 脏值 250/-3 钳回 0..100 + 超前
#     版本（99）整体拒绝
#   E 模板路径零波及：含曲面曲线的页存模板→应用成功（名称随模板走、
#     bandOpacity 等字段恢复出厂默认——模板 V2 字段序冻结不含新字段）
#
# 与 tests/PostCurveDatumPlane 同款设定：直接编译 src/PostCurve 模型层源文件
# （BUILD_STATIC 剥导出宏），不链 PostCurve DLL；mCurveDocController.cpp 的
# report* 引用 MxFunctions 两符号，测试内给空实现（测试路径不触 report*）。
# 全节用裸 CurveDocument（不经控制器；曲面无专用创建 API，createNode 直建）。
find_package(Qt5 CONFIG COMPONENTS Core Gui Widgets REQUIRED)

set(_postcurve_src "${CMAKE_CURRENT_SOURCE_DIR}/../../src/PostCurve")

add_executable(tst_mSurfaceStyleModel
    tst_mSurfaceStyleModel.cpp
    "${_postcurve_src}/CurveCore/mCurveDocController.cpp"
    "${_postcurve_src}/CurveCore/CurveDocument.cpp"
    "${_postcurve_src}/CurveCore/CurveDocSerialize.cpp"
    "${_postcurve_src}/CurveCore/ChartTypeProfile.cpp"
    "${_postcurve_src}/CurveCommands/CurveCommands.cpp"
    "${_postcurve_src}/CurveBarExtract.cpp"
    "${_postcurve_src}/mCurveAsciiReader.cpp"
    "${_postcurve_src}/mCurveDataSourceStore.cpp"
)

target_compile_features(tst_mSurfaceStyleModel PRIVATE cxx_std_17)
# BUILD_STATIC：PostCurveGlobal.h 的 POSTCURVE_EXPORT 与 mxfunctions_global.h 的
# MXFUNCTIONS_EXPORT 均退化为空（本地编译不导入 DLL 符号，MxFunctions 桩可定义）
target_compile_definitions(tst_mSurfaceStyleModel PRIVATE BUILD_STATIC)
target_include_directories(tst_mSurfaceStyleModel PRIVATE
    "${_postcurve_src}"
    "${MxFunctions_INC_DIR}"   #mGlobalSignals.h/mOutputMessage.h（report* 桩用）
    ${Qt5Core_INCLUDE_DIRS}
    ${Qt5Gui_INCLUDE_DIRS}
    ${Qt5Widgets_INCLUDE_DIRS}
)
target_link_libraries(tst_mSurfaceStyleModel PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets PchReader::PchReader)

set_target_properties(tst_mSurfaceStyleModel PROPERTIES FOLDER Tests)

add_test(NAME tst_mSurfaceStyleModel COMMAND $<TARGET_FILE:tst_mSurfaceStyleModel>)
set_tests_properties(tst_mSurfaceStyleModel PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:tst_mSurfaceStyleModel>")
# Qt5Core.dll 运行库：conan 包 bin 逐目录前置（同 tests/PostCurveDatumPlane 机制；
# MxTest_RUNTIME_PATH 由根 CMakeLists 烘焙：conan 运行库 + Basic install/bin）
set(_mxtest_path_mod "")
foreach(_dir ${MxTest_RUNTIME_PATH})
    list(APPEND _mxtest_path_mod "PATH=path_list_prepend:${_dir}")
endforeach()
get_filename_component(_qt_runtime_bin "${Qt5_DIR}/../../../bin" ABSOLUTE)
list(APPEND _mxtest_path_mod "PATH=path_list_prepend:${_qt_runtime_bin}")
set_tests_properties(tst_mSurfaceStyleModel PROPERTIES
    ENVIRONMENT_MODIFICATION "${_mxtest_path_mod}")
