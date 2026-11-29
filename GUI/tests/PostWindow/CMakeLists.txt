#-----------------------------------------------------------------------------
# PostWindow 回归测试
#
# 首批覆盖 mPostTreeModel（后处理树数据模型，自前处理共享树模型裁剪独立）：
# 建树骨架、index/parent 导航、键-索引往返、增删节点与信号、分组生命周期、
# data/setData 各角色、图标资源映射。全部用 QCoreApplication 即可运行（无头）。
#
# 第二批覆盖 mPostDeformation 纯逻辑（变形变量列表过滤/默认位移变量判定/
# 三分量标量场组装节点矢量场），QCoreApplication 即可运行（无头），
# 不触视口/渲染/读取器（applyDeformVariableField 依赖渲染端对象，不在无头范围）。
#
# 一个 QtTest 类一个可执行文件（各带 QTEST_MAIN，不能合并进同一目标）。
#
# 不实例化 mPostBrowserWindow（私有构造单例 + 强 GUI/停靠依赖），
# 窗口级用例待后续接缝成熟再补。
#-----------------------------------------------------------------------------

# 与 src/PostWindow/CMakeLists.txt 的目录级 include 保持一致
# （那里用 include_directories 目录作用域，不随目标传播，此处需自备）
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../src/PostWindow)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../src/Common)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../src/CommonWidgets)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../src/GUIFoundation)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../src/PreData)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../src/PostCommon)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../src/PostIOFile)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../src/PostCurve)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../src/IOFile)
# RebuildRender 头路径（mxr/view/*）：面板头直含渲染类型头（2026-11-21 起
# mPostDeformation.h 含 REBUILD_PostRenderTypes.h）；主库经 PRIVATE 链 MxRenderLib
# 取得该路径但不向消费者传播，测试须同样自备（Render_INC_DIR 由 FindRender.cmake 置于根作用域）
include_directories(${Render_INC_DIR})

# 显式携带 include 路径：本工程各模块 vcxproj 均未内嵌 Qt 头路径，
# 依赖外部 INCLUDE 环境变量（含 Core/Gui/Widgets 但未必含 Test），此处显式声明保证任何环境可编
# tst_mPostDeformation 经 mPostDeformation.h（QWidget 族）与 mPostGUIData.h（mPostDataBase.h）
# 需要 Widgets 与 BasicData 头路径
find_package(Qt5 CONFIG COMPONENTS Core Gui Widgets Test REQUIRED)

#-----------------------------------------------------------------------------
# conan 运行库全量路径（configure 期解析 conan 生成的 conanrunenv bat）：
# PostWindowd.dll 的传递依赖 OCC/CGM/qwt/ffmpeg/python 等都在 conan 包 bin，
# 仅注入 Basic+Qt 时测试进程 0xc0000135——此清单与 CMakePresets 的
# CONAN_RUNTIME_PATHS_DEBUG 同源，conan 依赖更新后重新配置即自动跟随
#-----------------------------------------------------------------------------
set(_conan_run_bat "${CMAKE_SOURCE_DIR}/conan_install/build/generators/conanrunenv-debug-x86_64.bat")
set(MxTest_CONAN_RUNTIME_DIRS "")
if(EXISTS "${_conan_run_bat}")
    file(READ "${_conan_run_bat}" _conanrun)
    string(REGEX MATCH "set \"PATH=([^\r\n]*)\"" _m "${_conanrun}")
    set(_dirs "${CMAKE_MATCH_1}")
    foreach(_d ${_dirs})
        # 跳过 %PATH% 尾串与空项；正斜杠目录（CGM code/bin）CMake 可直接处理
        if(_d AND NOT _d MATCHES "^%")
            list(APPEND MxTest_CONAN_RUNTIME_DIRS "${_d}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES MxTest_CONAN_RUNTIME_DIRS)
endif()
unset(_conanrun)
unset(_dirs)
unset(_d)
unset(_m)

#-----------------------------------------------------------------------------
# 公共设定包装（两测试目标同构：源文件→目标→注册 ctest）
#-----------------------------------------------------------------------------
function(add_postwindow_test TARGET_NAME)
    #可选 EXTRA_INCLUDES/EXTRA_LINKS：非 QtTest 形态测试的扩展面（NativeImportTest
    #直链 PostBridge/MxNativeReaders 静态库与 native 头，2026-11 native 重启）；
    #均为多值选项（空格分隔传参，分号串经 ${ARGN} 再展开会被拆成独立实参）
    cmake_parse_arguments(TST "" "RESULT_FILE" "EXTRA_INCLUDES;EXTRA_LINKS" ${ARGN})
    add_executable(${TARGET_NAME} ${TST_UNPARSED_ARGUMENTS})

    target_compile_features(${TARGET_NAME} PRIVATE cxx_std_17)
    target_include_directories(${TARGET_NAME} PRIVATE
        ${Qt5Core_INCLUDE_DIRS}
        ${Qt5Gui_INCLUDE_DIRS}
        ${Qt5Widgets_INCLUDE_DIRS}
        ${MxFunctions_INC_DIR}
        ${BasicData_INC_DIR}
        ${TST_EXTRA_INCLUDES}
    )
    # conan Qt5::Test 目标的 INTERFACE_INCLUDE_DIRECTORIES 只含 include/ 父目录且包在
    # CONFIG genex 里（解析不了 #include <QtTest>），显式补 QtTest 模块目录；
    # 测试源码同时使用 <QtTest/QtTest> 风格（仅需父目录），双保险
    target_include_directories(${TARGET_NAME} PRIVATE "${Qt5_DIR}/../../../include/QtTest")

    target_link_libraries(${TARGET_NAME} PRIVATE
        PostWindow
        MxFunctions      # mPostTreeModel.h 传递包含 mModelEnum/mModelStruct/mTreeModel 所需
        MechPreData      # tst_mPostDeformation 用 mPostGUIData（构造/析构在 PreData 库）
        CommonWidgets    # tst_mPanelBaseViewportFollow 直接实例化 mPanelBase（批次3）
        Qt5::Core
        Qt5::Gui         # MxFunctions 头内静态 PartColorLoop 引用 QVector4D（QtGui）
        Qt5::Widgets     # tst_mPostDeformation 经 mPostDeformation.h 传递包含 QWidget 族
        Qt5::Test
        # conan Qt5::Test 目标缺 IMPORTED_LOCATION（Qt5Test(d).lib 不进链接输入），按配置显式链
        "$<$<CONFIG:Debug>:${Qt5_DIR}/../../../lib/Qt5Testd.lib>"
        "$<$<NOT:$<CONFIG:Debug>>:${Qt5_DIR}/../../../lib/Qt5Test.lib>"
        Dbghelp          # CRT 断言钩子的栈回溯（SymInitialize/SymFromAddr）
        ${TST_EXTRA_LINKS}
    )

    set_target_properties(${TARGET_NAME} PROPERTIES FOLDER Tests)

    if(TST_RESULT_FILE)
        add_test(NAME ${TARGET_NAME}
            COMMAND $<TARGET_FILE:${TARGET_NAME}> -o ${TST_RESULT_FILE},txt)
    else()
        add_test(NAME ${TARGET_NAME} COMMAND $<TARGET_FILE:${TARGET_NAME}>)
    endif()
    #测试进程的 DLL 搜索路径：Qt/OSG 等运行库在 Conan 缓存目录、自研库在 Basic/*/install/bin
    # （根目录烘培为 MxTest_RUNTIME_PATH）。
    #工作目录设为 exe 所在目录（Debug/）：实测（2026-10-13）该环境下测试进程的
    #exe 目录与 PATH 搜索均异常失效、仅 CWD 解析可靠——自研 DLL（PostWindowd 等）
    #与 exe 同目录，经 CWD 兜底解析；Qt/Basic 运行库仍走下方 PATH 注入
    set_tests_properties(${TARGET_NAME} PROPERTIES
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:${TARGET_NAME}>")
    # 注意： ENVIRONMENT 属性按分号拆分列表，PATH 值内的分号会被拆散导致子进程 PATH 残缺，
    # 因此用 ENVIRONMENT_MODIFICATION（CMake>=3.22）逐目录前置，且运行时继承 ctest 自身 PATH
    set(_mxtest_path_mod "")
    foreach(_dir ${MxTest_RUNTIME_PATH})
        list(APPEND _mxtest_path_mod "PATH=path_list_prepend:${_dir}")
    endforeach()
    # Qt 运行库：conan Qt5 目标的 IMPORTED_LOCATION 只指向 lib 的 .lib，DLL 在包内 bin/；
    # "继承 ctest 自身 PATH"在干净 shell/CI（无 conan 激活环境）拿不到 Qt DLL，测试进程
    # 全线 0xc0000135——显式前置包内 bin（与上方 QtTest include/lib 的显式声明同理；
    # 2026-10-13 regen 后裸 shell 跑 ctest 复现定位）。conan 清单解析失败时此条兜底
    get_filename_component(_qt_runtime_bin "${Qt5_DIR}/../../../bin" ABSOLUTE)
    list(APPEND _mxtest_path_mod "PATH=path_list_prepend:${_qt_runtime_bin}")
    # Qt 平台插件：链接 Widgets 的测试经 QTEST_MAIN 实例化 QApplication，启动需
    # platforms/qwindows.dll——无 QT_PLUGIN_PATH 时弹"no Qt platform plugin could
    # be initialized"运行时库对话框（2026-10-13 regen 后实测复现）。显式前置包内
    # plugins 目录（与 CMakePresets 的 QT_PLUGIN_PATH_DEBUG 同源）
    get_filename_component(_qt_plugins "${Qt5_DIR}/../../../plugins" ABSOLUTE)
    list(APPEND _mxtest_path_mod "QT_PLUGIN_PATH=path_list_prepend:${_qt_plugins}")
    # conan 全量运行库（OCC/CGM/qwt/ffmpeg/python 等 PostWindowd.dll 传递依赖）：
    # 上方 configure 期自 conanrunenv bat 解析，见文件头注释
    foreach(_dir ${MxTest_CONAN_RUNTIME_DIRS})
        list(APPEND _mxtest_path_mod "PATH=path_list_prepend:${_dir}")
    endforeach()
    set_tests_properties(${TARGET_NAME} PROPERTIES
        ENVIRONMENT_MODIFICATION "${_mxtest_path_mod}")
    unset(_mxtest_path_mod)
    unset(_qt_runtime_bin)
endfunction()

add_postwindow_test(PostWindowTests tst_mPostTreeModel.cpp
    RESULT_FILE ${CMAKE_BINARY_DIR}/PostWindowTests-result.txt)
add_postwindow_test(PostWindowDeformationTests tst_mPostDeformation.cpp)
add_postwindow_test(PostResultRegistryTests tst_mPostResultRegistry.cpp)
add_postwindow_test(PostDerivedCaseStoreTests tst_mPostDerivedCaseStore.cpp)
# 视口上下文恢复纯决策（2026-11-26 计划单元2）：页签落点三级判定与面板恢复门据，
# 表驱动无 GUI 依赖；实现=src/Common/mViewportContextPolicy.h
add_postwindow_test(ViewportContextPolicyTests tst_mViewportContextPolicy.cpp)
# 后处理面板目录表（2026-11-26 计划单元5）：37 行/键唯一/三类数量与互斥划分，
# 实现=src/PostWindow/mPostPanelCatalog.h；面板新增/退役必须同步
add_postwindow_test(PostPanelCatalogTests tst_mPostPanelCatalog.cpp)
# 模型颜色渲染分桶→颜色映射纯函数（2026-11-23 工具栏接入）：按部件空表/
# 按材料按属性桶序赋色与无归属置灰 / default 占位置灰 / 色板循环 / 空桶
add_postwindow_test(PostModelColorMapTests tst_mPostModelColorMap.cpp)
# NativeImportTest（2026-11 native 重启）：商软五格式导入端到端——自包含部分
#（write_h3d 合成临时 H3D→mIONativeFile 导入线程→corpus 三登记+q 值面断言）恒跑；
# 真实样本冒烟按 MXDB_TEST_SAMPLE_FILE 环境变量在场自动附加。非 QtTest 形态
#（plain main），扩展面直链 PostBridge/MxNativeReaders 静态库（桥符号
# translateNativeModel/NativeValueSource 与 read_result/write_h3d 不经
# PostIOFiled.dll 导出，须静态链入测试体）+ native 头路径。
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostNativeImport.cpp")
    add_postwindow_test(NativeImportTest tst_mPostNativeImport.cpp
        # mIONativeFile.h 在 src/PostIOFile/NativeReadersIO/ 子目录，目录级 include
        # 只到 src/PostIOFile，须显式补；MxNativeReaders_INC_DIR 供 native_readers 头
        EXTRA_INCLUDES ${MxNativeReaders_INC_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/../../src/PostIOFile/NativeReadersIO
        EXTRA_LINKS PostIOFile PostBridge MxNativeReaders)
else()
    message(STATUS "tst_mPostNativeImport.cpp 未入库,跳过 NativeImportTest 注册")
endif()
# H3dExportTests（H3D 导出重写批次 B，2026-11-24）：导出适配层
# （src/PostIOFile/NativeReadersIO/mIONativeH3dExport）的无界面回归——本功能的主验证面：
# CellType/DiscreteKind 归类全量、可写类型写出回读、位移稀疏与整帧无值、复数结果命名、
# 派生分量省略/拒绝、层变量、取消、标准验证数据经语料构建后导出→read_h3d 回读/重新导入
# 逐值比对。与 NativeImportTest 同一扩展面（直链 PostBridge/MxNativeReaders 静态库 +
# native 头路径；Psapi 供手动性能模式量峰值内存）。非 QtTest 形态（plain main）；
# `--perf <数据目录> <输出目录> [Explicit|Implicit] [最多帧数]` 为界面侧性能基线的手动
# 模式，不进 ctest（用法见源文件头注：`--perf <数据目录> <输出目录> …`；另有手动审计
# 模式 `--invariants <数据目录>`）。
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostH3dExport.cpp")
    add_postwindow_test(H3dExportTests tst_mPostH3dExport.cpp
        EXTRA_INCLUDES ${MxNativeReaders_INC_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/../../src/PostIOFile/NativeReadersIO
        EXTRA_LINKS PostIOFile PostBridge MxNativeReaders Psapi)
else()
    message(STATUS "tst_mPostH3dExport.cpp 未入库,跳过 H3dExportTests 注册")
endif()
# 批次A1 派生帧接口回归（tst_mPostDerivedFrames）随 mPostDataBase 库族退役整件
# 退役（X1 删类；X2 收口补漏落定——被测接口已无实现，corpus 侧派生工况的回归
# 如有需求由后续批在 PostSourceBridge 侧补建）
# 批次B：包络归约纯函数（mPostDerivedCaseEngine 静态函数，符号在 PostWindowd.dll，
# 函数公共链接表的 PostWindow 即够，无需额外链接）
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostEnvelopeReduce.cpp")
    add_postwindow_test(PostEnvelopeReduceTests tst_mPostEnvelopeReduce.cpp
        RESULT_FILE ${CMAKE_BINARY_DIR}/PostEnvelopeReduceTests-result.txt)
else()
    message(STATUS "tst_mPostEnvelopeReduce.cpp 未入库,跳过 PostEnvelopeReduceTests 注册")
endif()
# 2026-11-25 派生工况全变量目标枚举纯函数（mPostDerivedCaseEngine 静态函数：
# 目标交集/层名/复部/三分量合量，符号在 PostWindowd.dll，包络归约测试同款链接）
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostDerivedCaseTargets.cpp")
    add_postwindow_test(PostDerivedCaseTargetTests tst_mPostDerivedCaseTargets.cpp
        RESULT_FILE ${CMAKE_BINARY_DIR}/PostDerivedCaseTargetTests-result.txt)
else()
    message(STATUS "tst_mPostDerivedCaseTargets.cpp 未入库,跳过 PostDerivedCaseTargetTests 注册")
endif()
# 向量图接入：参数折算纯函数（mPostVectorPlot detail 族，符号在 PostWindowd.dll，
# 函数公共链接表的 PostWindow 即够；RESULT_FILE 落盘同上）
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostVectorPlotLogic.cpp")
    add_postwindow_test(PostVectorPlotLogicTests tst_mPostVectorPlotLogic.cpp
        RESULT_FILE ${CMAKE_BINARY_DIR}/PostVectorPlotLogicTests-result.txt)
else()
    message(STATUS "tst_mPostVectorPlotLogic.cpp 未入库,跳过 PostVectorPlotLogicTests 注册")
endif()
# 截面剖切接入：渲染装配/校验纯函数（mPostSectionCut detail 族，符号在 PostWindowd.dll，
# 函数公共链接表的 PostWindow 即够；RESULT_FILE 落盘同上）
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostSectionCutLogic.cpp")
    add_postwindow_test(PostSectionCutLogicTests tst_mPostSectionCutLogic.cpp
        RESULT_FILE ${CMAKE_BINARY_DIR}/PostSectionCutLogicTests-result.txt)
else()
    message(STATUS "tst_mPostSectionCutLogic.cpp 未入库,跳过 PostSectionCutLogicTests 注册")
endif()
# 统一编辑契约（mPostObjectEditController）：即时保存状态行显隐时序回归
# （2026-11-24 截面剖切"即时保存"下方字样闪烁——编辑后待自动保存的间隙状态行
# 先显后隐）。footer 显隐需真实 QWidget：QApplication + offscreen 平台无头运行；
# 符号在 PostWindowd.dll，函数公共链接表的 PostWindow 即够
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostObjectEditors.cpp")
    add_postwindow_test(PostObjectEditorsTests tst_mPostObjectEditors.cpp
        RESULT_FILE ${CMAKE_BINARY_DIR}/PostObjectEditorsTests-result.txt)
else()
    message(STATUS "tst_mPostObjectEditors.cpp 未入库,跳过 PostObjectEditorsTests 注册")
endif()
# 云图图例值域决策表（mPostLegendRange 纯函数，符号在 PostWindowd.dll）：模式 × 图例
# 范围的取值顺序、三个回退、范围档文本解析（图例"模式=显示部件"修复）。只依赖
# Qt 容器，QCoreApplication 无头运行；RESULT_FILE 落盘同上
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostLegendRange.cpp")
    add_postwindow_test(PostLegendRangeTests tst_mPostLegendRange.cpp
        RESULT_FILE ${CMAKE_BINARY_DIR}/PostLegendRangeTests-result.txt)
else()
    message(STATUS "tst_mPostLegendRange.cpp 未入库,跳过 PostLegendRangeTests 注册")
endif()
# 视口激活绑回判据（mPostViewportBindBack 头内联纯函数，无窗口依赖）：视口绑定类
# 条目（曲线/报告/路径，按云图视口名登记）与裸初始视口不绑回，存量派生条目按类型
# 带出菜单页名。视图页双击云图视口跳"分析报告"的回归（2026-11-26）。只依赖 Qt 容器，
# QCoreApplication 无头运行；RESULT_FILE 落盘同上
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostViewportBindBack.cpp")
    add_postwindow_test(PostViewportBindBackTests tst_mPostViewportBindBack.cpp
        RESULT_FILE ${CMAKE_BINARY_DIR}/PostViewportBindBackTests-result.txt)
else()
    message(STATUS "tst_mPostViewportBindBack.cpp 未入库,跳过 PostViewportBindBackTests 注册")
endif()
# 坐标系定义点标记的显示规则（mPostCoordinatePoints 头内联纯函数，无窗口依赖）：置位才算
# 定义点（不按坐标非零）、基准轴方式只留原点、定义点→局部轴槽/颜色、标记键不撞三轴
# 符号键。三点拾取创建坐标系后看不出由哪三个点定义的回归（2026-11-26）。只依赖 Qt 容器，
# QCoreApplication 无头运行；RESULT_FILE 落盘同上
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostCoordinatePoints.cpp")
    add_postwindow_test(PostCoordinatePointTests tst_mPostCoordinatePoints.cpp
        RESULT_FILE ${CMAKE_BINARY_DIR}/PostCoordinatePointTests-result.txt)
else()
    message(STATUS "tst_mPostCoordinatePoints.cpp 未入库,跳过 PostCoordinatePointTests 注册")
endif()
# 坐标系显隐共享口径（mPostCoordinateVisibilityPolicy 头内联纯函数，无窗口依赖）：
# 三轴符号键空间（与面板 symbolKeyOf/定义点标记键不撞）、无覆盖值默认显隐
# （全局显/文件隐/用户显）、"隐藏其他"目标集合。显隐态驱动回归（2026-11-26）。
# 只依赖 Qt 容器，QCoreApplication 无头运行；RESULT_FILE 落盘同上
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostCoordinateVisibilityPolicy.cpp")
    add_postwindow_test(PostCoordinateVisibilityPolicyTests tst_mPostCoordinateVisibilityPolicy.cpp
        RESULT_FILE ${CMAKE_BINARY_DIR}/PostCoordinateVisibilityPolicyTests-result.txt)
else()
    message(STATUS "tst_mPostCoordinateVisibilityPolicy.cpp 未入库,跳过 PostCoordinateVisibilityPolicyTests 注册")
endif()
# 结果语料登记表单测（2026-11-26 后处理模型树显示先前模型内容修复）：登记表发放面
# （mIMxdbFileNewChain）的名字解析口径——点名直查/查无不回落/空名解析不出当前模型时
# 取键序首条（原"空名恒首条"口径的基线），与模型持有登记——同名多模型全部释放才
# 回收、回收连带帧表与文件名键、会话换代后旧持有不误删新会话。会话用 shared_ptr<void>
# 替身只比地址，不还原 PostCorpus。符号在 PostIOFiled.dll（PostWindow 对它的链接不
# 传播），经 EXTRA_LINKS 直链（NativeImportTest 同款扩展面）。QCoreApplication 无头
# 运行；"空名跟随当前模型"的非空分支依赖真实视口，由 GUI 脚本走查覆盖
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostCorpusRegistry.cpp")
    add_postwindow_test(PostCorpusRegistryTests tst_mPostCorpusRegistry.cpp
        RESULT_FILE ${CMAKE_BINARY_DIR}/PostCorpusRegistryTests-result.txt
        EXTRA_LINKS PostIOFile)
else()
    message(STATUS "tst_mPostCorpusRegistry.cpp 未入库,跳过 PostCorpusRegistryTests 注册")
endif()
# 批次3两套件源文件尚未入库（2026-10-29 核实：全分支无历史）,源缺席时守卫跳过,
# 否则 add_executable 无源使 generate 整体失败、拖垮全部测试注册
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPostViewportNaming.cpp")
    add_postwindow_test(PostViewportNamingTests tst_mPostViewportNaming.cpp)
else()
    message(STATUS "tst_mPostViewportNaming.cpp 未入库,跳过 PostViewportNamingTests 注册")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mPanelBaseViewportFollow.cpp")
    add_postwindow_test(PanelBaseViewportFollowTests tst_mPanelBaseViewportFollow.cpp)
else()
    message(STATUS "tst_mPanelBaseViewportFollow.cpp 未入库,跳过 PanelBaseViewportFollowTests 注册")
endif()

#-----------------------------------------------------------------------------
# PostWindow 与 MainWindow 编译隔离守卫（防倒退棘轮，脚本自 src 根定位）
#-----------------------------------------------------------------------------
find_program(MxBASH_EXECUTABLE bash)
if(MxBASH_EXECUTABLE)
    add_test(NAME PostWindowIsolation
        COMMAND ${MxBASH_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_postwindow_isolation.sh)
else()
    message(STATUS "未找到 bash，跳过 PostWindowIsolation 测试注册（Git for Windows 环境应自带）")
endif()
