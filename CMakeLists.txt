# Gearhead Garage: a portable reimplementation of the Snap-on Gearhead Garage (1999) game engine
cmake_minimum_required(VERSION 3.13)
project(gearhead-garage VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GHG_WITH_SDL "Build the game (needs SDL2); off builds only the toolchain checks" ON)

if(MSVC)
	add_compile_options(/W4)
else()
	add_compile_options(-Wall -Wextra -Wpedantic)
endif()
if(MINGW)
	# No libgcc, libstdc++ or winpthread DLLs to ship next to the executable
	add_link_options(-static)
endif()

# Toolchain check: the C++17 features the code may rely on, no dependencies
add_executable(cxx-check tools/cxx_check_main.cpp src/core/cxx_check.cpp)
target_include_directories(cxx-check PRIVATE src)

if(GHG_WITH_SDL)
	include(cmake/sdl2.cmake)
	find_package(Threads REQUIRED)
	file(GLOB GHG_SOURCES CONFIGURE_DEPENDS
		src/main.cpp
		src/compat/common/*.cpp
		src/compat/graphics/*.cpp
		src/core/*.cpp
		src/formats/*.cpp
		src/game/*.cpp
		src/platform/*.cpp
		src/render/*.cpp)
	add_executable(gearhead-garage ${GHG_SOURCES})
	# src/compat: the transitional ScummVM-like API (common/..., graphics/...)
	target_include_directories(gearhead-garage PRIVATE src src/compat)
	target_compile_definitions(gearhead-garage PRIVATE GHG_VERSION="${PROJECT_VERSION}")
	target_link_libraries(gearhead-garage PRIVATE Threads::Threads)
	# The engine code overrides many event handlers without using every argument
	if(NOT MSVC)
		target_compile_options(gearhead-garage PRIVATE -Wno-unused-parameter -Wno-reorder)
	endif()
	if(TARGET SDL2::SDL2main)
		target_link_libraries(gearhead-garage PRIVATE SDL2::SDL2main)
	endif()
	if(GHG_STATIC_SDL2 AND TARGET SDL2::SDL2-static)
		target_link_libraries(gearhead-garage PRIVATE SDL2::SDL2-static)
	else()
		target_link_libraries(gearhead-garage PRIVATE SDL2::SDL2)
		# Windows: SDL2.dll next to the executable
		if(WIN32)
			add_custom_command(TARGET gearhead-garage POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:gearhead-garage>)
		endif()
	endif()
endif()
