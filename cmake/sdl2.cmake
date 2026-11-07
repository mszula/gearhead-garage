# SDL2 as the imported targets SDL2::SDL2 and (where it exists) SDL2::SDL2main.
#
# GHG_SDL2_ROOT=<dir with include/SDL2 and lib> skips SDL2's own CMake config and uses that tree
# directly. Needed for the SDL2 2.30.10 MinGW package, whose config refers to the build machine's
# paths (/tmp/tardir/...); the DLL is looked for in <dir>/bin.
set(GHG_SDL2_ROOT "" CACHE PATH "SDL2 development tree to use without its CMake config")

# Emscripten: its SDL2 port, fetched and built by emcc itself on first use
if(EMSCRIPTEN)
	add_library(SDL2::SDL2 INTERFACE IMPORTED)
	set_target_properties(SDL2::SDL2 PROPERTIES
		INTERFACE_COMPILE_OPTIONS "-sUSE_SDL=2"
		INTERFACE_LINK_OPTIONS "-sUSE_SDL=2")
	return()
endif()

if(NOT GHG_SDL2_ROOT)
	find_package(SDL2 REQUIRED CONFIG)
	return()
endif()

find_path(GHG_SDL2_INCLUDE_DIR SDL.h PATHS "${GHG_SDL2_ROOT}/include/SDL2" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
find_library(GHG_SDL2_LIBRARY SDL2 PATHS "${GHG_SDL2_ROOT}/lib" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
find_library(GHG_SDL2MAIN_LIBRARY SDL2main PATHS "${GHG_SDL2_ROOT}/lib" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
if(NOT GHG_SDL2_INCLUDE_DIR OR NOT GHG_SDL2_LIBRARY)
	message(FATAL_ERROR "No SDL2 headers or library in GHG_SDL2_ROOT=${GHG_SDL2_ROOT}")
endif()

if(WIN32)
	set(_ghg_sdl2_dll "${GHG_SDL2_ROOT}/bin/SDL2.dll")
	if(NOT EXISTS "${_ghg_sdl2_dll}")
		message(FATAL_ERROR "No ${_ghg_sdl2_dll}")
	endif()
	add_library(SDL2::SDL2 SHARED IMPORTED)
	set_target_properties(SDL2::SDL2 PROPERTIES
		IMPORTED_IMPLIB "${GHG_SDL2_LIBRARY}"
		IMPORTED_LOCATION "${_ghg_sdl2_dll}")
else()
	add_library(SDL2::SDL2 UNKNOWN IMPORTED)
	set_target_properties(SDL2::SDL2 PROPERTIES IMPORTED_LOCATION "${GHG_SDL2_LIBRARY}")
endif()
set_target_properties(SDL2::SDL2 PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${GHG_SDL2_INCLUDE_DIR}")

if(GHG_SDL2MAIN_LIBRARY)
	add_library(SDL2::SDL2main STATIC IMPORTED)
	set_target_properties(SDL2::SDL2main PROPERTIES IMPORTED_LOCATION "${GHG_SDL2MAIN_LIBRARY}")
	if(MINGW)
		# Keep SDL2main's WinMain in the link, as SDL2's own config does
		set_target_properties(SDL2::SDL2main PROPERTIES
			INTERFACE_LINK_OPTIONS "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:-Wl,--undefined=WinMain>")
	endif()
endif()
message(STATUS "SDL2 from ${GHG_SDL2_ROOT}")
