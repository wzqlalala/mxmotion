get_filename_component(_adv_root "${CMAKE_CURRENT_SOURCE_DIR}/../../../.." ABSOLUTE)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../../plugins/Vehicle/CMakeLists.txt")
    # 独立交付时，plugins 与 src 为同级目录。
    get_filename_component(_adv_root "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
elseif(NOT EXISTS "${_adv_root}/plugins/Vehicle/CMakeLists.txt")
    # 内网工作区使用目录联接，CMake 的源路径可能仍指向 Software/Common。
    get_filename_component(_adv_root "${CMAKE_SOURCE_DIR}/../../../../.." ABSOLUTE)
endif()
# 几何交换只使用与 GUI 中 TKDESTEP.dll 一致的 SDK，不改变求解器与主工作台的几何 ABI。
set(MX_ADVANCED_CAD_SDK "${_adv_root}/.local/base-ws-20261127/ThirdLib/thirdparty_release/OpenCASCADE_1" CACHE PATH "STEP 交换开发包")
if(NOT EXISTS "${MX_ADVANCED_CAD_SDK}/include/TopoDS_Shape.hxx")
    message(FATAL_ERROR "请将 MX_ADVANCED_CAD_SDK 指向与 GUI 版本一致的几何交换开发包")
endif()
target_include_directories(MxExt_Motion PRIVATE "${MX_ADVANCED_CAD_SDK}/include")
foreach(_tk TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep TKGeomAlgo TKTopAlgo TKPrim TKBO TKBool TKMesh TKDESTEP TKXSBase TKDE TKShHealing)
    target_link_libraries(MxExt_Motion PRIVATE "${MX_ADVANCED_CAD_SDK}/lib/${_tk}.lib")
endforeach()
add_subdirectory("${_adv_root}/plugins/Vehicle" "${CMAKE_CURRENT_BINARY_DIR}/Vehicle")
add_dependencies(MxExt_Motion MxExt_Vehicle)
