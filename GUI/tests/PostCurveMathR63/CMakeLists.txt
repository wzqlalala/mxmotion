# PostCurveMathR63 函数库 Templex 语义对齐验收自测（R63/T63-1，纯控制台断言，
# 退出码=失败数）
#
# 结构与 tests/PostCurveMath 同款（直接编译 src/PostCurve 三个数学源文件，
# BUILD_STATIC 剥导出宏，不链 PostCurve DLL，仅依赖 Qt5 Core/Gui）。
# 覆盖 R63 改动函数族的官方算例断言（help.altair.com 2025 Templex/Math
# Reference），与 tst_mCurveMath/qa_mCurveMath 互为独立。
find_package(Qt5 CONFIG COMPONENTS Core Gui REQUIRED)

set(_postcurve_src "${CMAKE_CURRENT_SOURCE_DIR}/../../src/PostCurve")

add_executable(tst_mCurveMathR63
    tst_mCurveMathR63.cpp
    "${_postcurve_src}/mCurveMathExpression.cpp"
    "${_postcurve_src}/mCurveMathFunctions.cpp"
    "${_postcurve_src}/mCurveExpressionEvaluator.cpp"
)

target_compile_features(tst_mCurveMathR63 PRIVATE cxx_std_17)
# BUILD_STATIC：PostCurveGlobal.h 的 POSTCURVE_EXPORT 退化为空（本地编译不导入 DLL 符号）
target_compile_definitions(tst_mCurveMathR63 PRIVATE BUILD_STATIC)
target_include_directories(tst_mCurveMathR63 PRIVATE
    "${_postcurve_src}"
    ${Qt5Core_INCLUDE_DIRS}
    ${Qt5Gui_INCLUDE_DIRS}   # PostCurveGlobal.h 含 QColor（内联表函数，仅编译期需要头）
)
target_link_libraries(tst_mCurveMathR63 PRIVATE Qt5::Core Qt5::Gui)

set_target_properties(tst_mCurveMathR63 PROPERTIES FOLDER Tests)

add_test(NAME tst_mCurveMathR63 COMMAND $<TARGET_FILE:tst_mCurveMathR63>)
set_tests_properties(tst_mCurveMathR63 PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:tst_mCurveMathR63>")
# Qt5Core.dll 运行库：conan 包 bin 逐目录前置（同 tests/PostCurveMath 机制；
# MxTest_RUNTIME_PATH 由根 CMakeLists 烘焙：conan 运行库 + Basic install/bin）
set(_r63_path_mod "")
foreach(_dir ${MxTest_RUNTIME_PATH})
    list(APPEND _r63_path_mod "PATH=path_list_prepend:${_dir}")
endforeach()
get_filename_component(_qt_runtime_bin_r63 "${Qt5_DIR}/../../../bin" ABSOLUTE)
list(APPEND _r63_path_mod "PATH=path_list_prepend:${_qt_runtime_bin_r63}")
set_tests_properties(tst_mCurveMathR63 PROPERTIES
    ENVIRONMENT_MODIFICATION "${_r63_path_mod}")
