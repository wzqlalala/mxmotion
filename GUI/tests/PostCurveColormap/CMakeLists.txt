# PostCurve 三维图色板属性化（R62/T62-1 建，T62-2 二次拍板口径修正）模型层
# 无头自测（纯控制台断言，退出码=失败数）
#
# 覆盖（R62"色板升级为图表级持久属性：初始化冻结+样式页色板下拉"模型与
# 序列化对应条目）：
#   A 初始色板常量单一来源：default3DColormapName→Jet（20261120 二次拍板
#     T62-2 统一 Jet 与类型无关，旧按类型映射 derivedColormapName 退役）
#     + colormapPresetNames 11 项=引擎预设名与顺序
#   B 入档初始化冻结（真控制器命令栈）：首曲线入档（set3DSeriesData 单一
#     接缝）写统一初值 Jet（曲面/瀑布/三维线/柱状/未知类型恒 Jet）；独立
#     命令撤销=字段回到空、重做复位；宏内入档（瀑布页 Apply 口径）一次
#     撤销节点+字段整体还原；删除/隐藏/再入档后字段不变（冻结）；2D 图表
#     不初始化
#   C 用户改选与撤销往返：kColormapName 单命令提交、Ctrl+Z 撤销回初值、
#     redo 复位、同值零命令（控制器短路）
#   D 序列化 V18 往返：快照版本 >=18；字段无损往返+重存字节级一致
#   E 旧档归一：V17 手构字节块（无字段段）载入统一 Jet 归一（不再按类型；
#     含首条隐藏取次条可见[可见性门控]/无曲线保持空）；V18 手构字段原样
#     保留
#
# 与 tests/PostCurveSurfaceStyle 同款设定：直接编译 src/PostCurve 模型层源
# 文件（BUILD_STATIC 剥导出宏），不链 PostCurve DLL；mCurveDocController.cpp
# 的 report* 引用 MxFunctions 两符号，测试内给空实现（测试路径不触 report*）。
# B/C 节用真控制器单例（命令栈语义），D/E 节用裸 CurveDocument（序列化）。
find_package(Qt5 CONFIG COMPONENTS Core Gui Widgets REQUIRED)

set(_postcurve_src "${CMAKE_CURRENT_SOURCE_DIR}/../../src/PostCurve")

add_executable(tst_mColormapModel
    tst_mColormapModel.cpp
    "${_postcurve_src}/CurveCore/mCurveDocController.cpp"
    "${_postcurve_src}/CurveCore/CurveDocument.cpp"
    "${_postcurve_src}/CurveCore/CurveDocSerialize.cpp"
    "${_postcurve_src}/CurveCore/ChartTypeProfile.cpp"
    "${_postcurve_src}/CurveCommands/CurveCommands.cpp"
    "${_postcurve_src}/CurveBarExtract.cpp"
    "${_postcurve_src}/mCurveAsciiReader.cpp"
    "${_postcurve_src}/mCurveDataSourceStore.cpp"
)

target_compile_features(tst_mColormapModel PRIVATE cxx_std_17)
# BUILD_STATIC：PostCurveGlobal.h 的 POSTCURVE_EXPORT 与 mxfunctions_global.h 的
# MXFUNCTIONS_EXPORT 均退化为空（本地编译不导入 DLL 符号，MxFunctions 桩可定义）
target_compile_definitions(tst_mColormapModel PRIVATE BUILD_STATIC)
target_include_directories(tst_mColormapModel PRIVATE
    "${_postcurve_src}"
    "${MxFunctions_INC_DIR}"   #mGlobalSignals.h/mOutputMessage.h（report* 桩用）
    ${Qt5Core_INCLUDE_DIRS}
    ${Qt5Gui_INCLUDE_DIRS}
    ${Qt5Widgets_INCLUDE_DIRS}
)
target_link_libraries(tst_mColormapModel PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets PchReader::PchReader)

set_target_properties(tst_mColormapModel PROPERTIES FOLDER Tests)

add_test(NAME tst_mColormapModel COMMAND $<TARGET_FILE:tst_mColormapModel>)
set_tests_properties(tst_mColormapModel PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:tst_mColormapModel>")
# Qt5Core.dll 运行库：conan 包 bin 逐目录前置（同 tests/PostCurveSurfaceStyle 机制；
# MxTest_RUNTIME_PATH 由根 CMakeLists 烘焙：conan 运行库 + Basic install/bin）
set(_mxtest_path_mod "")
foreach(_dir ${MxTest_RUNTIME_PATH})
    list(APPEND _mxtest_path_mod "PATH=path_list_prepend:${_dir}")
endforeach()
get_filename_component(_qt_runtime_bin "${Qt5_DIR}/../../../bin" ABSOLUTE)
list(APPEND _mxtest_path_mod "PATH=path_list_prepend:${_qt_runtime_bin}")
set_tests_properties(tst_mColormapModel PROPERTIES
    ENVIRONMENT_MODIFICATION "${_mxtest_path_mod}")
