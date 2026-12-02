cmake_minimum_required(VERSION 3.16)
cmake_policy(SET CMP0091 NEW)

project(MechLauncher)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(CMAKE_INSTALL_PREFIX ${CMAKE_CURRENT_SOURCE_DIR}/install)

if(WIN32)
	add_executable(${PROJECT_NAME} WIN32 main.cpp logo.rc)
else()
	add_executable(${PROJECT_NAME} main.cpp)
endif()

set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "MotionLauncher")

if(MSVC)
	target_compile_options(${PROJECT_NAME} PRIVATE /utf-8 /EHsc /O2)
	target_link_options(${PROJECT_NAME} PRIVATE /ENTRY:mainCRTStartup)
	target_link_libraries(${PROJECT_NAME} PRIVATE shell32 user32)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

install(TARGETS ${PROJECT_NAME} DESTINATION bin)
