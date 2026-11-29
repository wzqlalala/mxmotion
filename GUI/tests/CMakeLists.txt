# 回归测试聚合:各模块测试目录逐个挂入(根 CMakeLists 经
# tests/CMakeLists.txt 存在性判断决定是否注册 ctest)
add_subdirectory(PostWindow)
# tests/PostCurve 尚未入库(ce0d8733 仅挂目录未提交内容),守卫避免 configure 失败
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PostCurve/CMakeLists.txt")
    add_subdirectory(PostCurve)
endif()
add_subdirectory(PostCurveMath)
add_subdirectory(PostCurveAscii)
add_subdirectory(PostCurve3D)
add_subdirectory(PostCurveDocName)
# PostCurve 三维基准面（R41-T41-2）模型层无头自测
add_subdirectory(PostCurveDatumPlane)
# PostCurve 曲面外观三件（R57 颜色/不透明度/云图）模型层无头自测
add_subdirectory(PostCurveSurfaceStyle)
# PostCurve 曲面外观三件（R57）离屏渲染像素回归（着色器静默编译失败缺陷类兜底）
# 注：tests/PostCurveSurfaceStyleRender 目录上游尚未入库（f2e47297d 漏 add），
# 在场才挂载，避免拉取侧 configure 因目录缺失直接失败。
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PostCurveSurfaceStyleRender/CMakeLists.txt")
    add_subdirectory(PostCurveSurfaceStyleRender)
endif()
# PostCurve 三维图色板属性化（R62/T62-1）模型层无头自测
add_subdirectory(PostCurveColormap)
# PostCurve 定义曲线函数库 Templex 语义对齐验收（R63/T63-1）模型层无头自测
add_subdirectory(PostCurveMathR63)
