# PostCurveMath 自研数学引擎/函数库无头自测（纯控制台断言，退出码=失败数）
#
# 直接编译 src/PostCurve 的三个数学源文件（BUILD_STATIC 剥导出宏），
# 不链 PostCurve DLL——规避其 GUI/资源依赖链；仅依赖 Qt5 Core。
# 运行时 Qt5Core.dll 在 conan 包 bin（同 tests/PostWindow 的 PATH 前置机制）。
find_package(Qt5 CONFIG COMPONENTS Core Gui REQUIRED)

set(_postcurve_src "${CMAKE_CURRENT_SOURCE_DIR}/../../src/PostCurve")

add_executable(tst_mCurveMath
    tst_mCurveMath.cpp
    "${_postcurve_src}/mCurveMathExpression.cpp"
    "${_postcurve_src}/mCurveMathFunctions.cpp"
    "${_postcurve_src}/mCurveExpressionEvaluator.cpp"
)

target_compile_features(tst_mCurveMath PRIVATE cxx_std_17)
# BUILD_STATIC：PostCurveGlobal.h 的 POSTCURVE_EXPORT 退化为空（本地编译不导入 DLL 符号）
target_compile_definitions(tst_mCurveMath PRIVATE BUILD_STATIC)
target_include_directories(tst_mCurveMath PRIVATE
    "${_postcurve_src}"
    ${Qt5Core_INCLUDE_DIRS}
    ${Qt5Gui_INCLUDE_DIRS}   # PostCurveGlobal.h 含 QColor（内联表函数，仅编译期需要头）
)
target_link_libraries(tst_mCurveMath PRIVATE Qt5::Core Qt5::Gui)

set_target_properties(tst_mCurveMath PROPERTIES FOLDER Tests)

add_test(NAME tst_mCurveMath COMMAND $<TARGET_FILE:tst_mCurveMath>)
set_tests_properties(tst_mCurveMath PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:tst_mCurveMath>")
# Qt5Core.dll 运行库：conan 包 bin 逐目录前置（同 tests/PostWindow 机制；
# MxTest_RUNTIME_PATH 由根 CMakeLists 烘焙：conan 运行库 + Basic install/bin）
set(_mxtest_path_mod "")
foreach(_dir ${MxTest_RUNTIME_PATH})
    list(APPEND _mxtest_path_mod "PATH=path_list_prepend:${_dir}")
endforeach()
get_filename_component(_qt_runtime_bin "${Qt5_DIR}/../../../bin" ABSOLUTE)
list(APPEND _mxtest_path_mod "PATH=path_list_prepend:${_qt_runtime_bin}")
set_tests_properties(tst_mCurveMath PROPERTIES
    ENVIRONMENT_MODIFICATION "${_mxtest_path_mod}")

# =============================================================================
# QA 独立验证目标（qa_mCurveMath.cpp，黄金值来自 qa_reference.py）
# 与 tst_mCurveMath 同款设定：编译三个 src 源文件 + BUILD_STATIC + Qt5 Core/Gui
# =============================================================================
add_executable(tst_mCurveMathQA
    qa_mCurveMath.cpp
    "${_postcurve_src}/mCurveMathExpression.cpp"
    "${_postcurve_src}/mCurveMathFunctions.cpp"
    "${_postcurve_src}/mCurveExpressionEvaluator.cpp"
)

target_compile_features(tst_mCurveMathQA PRIVATE cxx_std_17)
target_compile_definitions(tst_mCurveMathQA PRIVATE BUILD_STATIC)
target_include_directories(tst_mCurveMathQA PRIVATE
    "${_postcurve_src}"
    ${Qt5Core_INCLUDE_DIRS}
    ${Qt5Gui_INCLUDE_DIRS}
)
target_link_libraries(tst_mCurveMathQA PRIVATE Qt5::Core Qt5::Gui)

set_target_properties(tst_mCurveMathQA PROPERTIES FOLDER Tests)

add_test(NAME tst_mCurveMathQA COMMAND $<TARGET_FILE:tst_mCurveMathQA>)
set_tests_properties(tst_mCurveMathQA PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:tst_mCurveMathQA>")
set(_qa_path_mod "")
foreach(_dir ${MxTest_RUNTIME_PATH})
    list(APPEND _qa_path_mod "PATH=path_list_prepend:${_dir}")
endforeach()
get_filename_component(_qt_runtime_bin_qa "${Qt5_DIR}/../../../bin" ABSOLUTE)
list(APPEND _qa_path_mod "PATH=path_list_prepend:${_qt_runtime_bin_qa}")
set_tests_properties(tst_mCurveMathQA PROPERTIES
    ENVIRONMENT_MODIFICATION "${_qa_path_mod}")

# =============================================================================
# BUG-1 修复验证可执行（不注册 ctest，手动运行）：
#   intersect(p1w1c11.y, p1w1c8.y)（a=4 点, b=2 点）——原缺陷为越界读
#   （Debug 下 qvector.h(444) 断言中止）；修复后应报
#   "两曲线点数须一致（同 x 约定：4 ≠ 2）"。退出码 0=修复有效，1=缺陷复现。
# =============================================================================
add_executable(tst_mCurveMathQA_oob qa_oob_repro.cpp
    "${_postcurve_src}/mCurveMathExpression.cpp"
    "${_postcurve_src}/mCurveMathFunctions.cpp"
    "${_postcurve_src}/mCurveExpressionEvaluator.cpp"
)
target_compile_features(tst_mCurveMathQA_oob PRIVATE cxx_std_17)
target_compile_definitions(tst_mCurveMathQA_oob PRIVATE BUILD_STATIC)
target_include_directories(tst_mCurveMathQA_oob PRIVATE
    "${_postcurve_src}"
    ${Qt5Core_INCLUDE_DIRS}
    ${Qt5Gui_INCLUDE_DIRS}
)
target_link_libraries(tst_mCurveMathQA_oob PRIVATE Qt5::Core Qt5::Gui)
set_target_properties(tst_mCurveMathQA_oob PROPERTIES FOLDER Tests)
