# Gearhead Garage: a portable reimplementation of the Snap-on Gearhead Garage (1999) game engine
cmake_minimum_required(VERSION 3.13)
project(gearhead-garage VERSION 0.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GHG_WITH_SDL "Build the game (needs SDL2); off builds the libraries, the unit tests and the toolchain check" ON)
option(GHG_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(GHG_STATIC_RUNTIME "Link libstdc++ and libgcc statically (Linux packages: only glibc and SDL2 on the device)" OFF)

if(MSVC)
	add_compile_options(/W4)
else()
	add_compile_options(-Wall -Wextra -Wpedantic)
	# No fused multiply-add: Clang (and GCC on ARM) would fuse a*b+c where the CPU can, and the
	# 3D views would differ by a texel here and there between platforms; costs nothing measurable
	add_compile_options(-ffp-contract=off)
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	# ARM GCC notes an ABI change of GCC 7 for every std::vector iterator argument
	add_compile_options(-Wno-psabi)
endif()
if(MINGW)
	# No libgcc, libstdc++ or winpthread DLLs to ship next to the executable
	add_link_options(-static)
endif()
if(GHG_STATIC_RUNTIME AND NOT MINGW)
	add_link_options(-static-libstdc++ -static-libgcc)
endif()
if(GHG_SANITIZE)
	add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
	add_link_options(-fsanitize=address,undefined)
endif()

find_package(Threads REQUIRED)

# Toolchain check: the C++17 features the code may rely on, no dependencies
add_executable(cxx-check tools/cxx_check_main.cpp src/core/cxx_check.cpp)
target_include_directories(cxx-check PRIVATE src)

# Everything that does not need SDL: core types, file formats, the rasteriser, the mixer, files
file(GLOB GHG_BASE_SOURCES CONFIGURE_DEPENDS
	src/core/*.cpp
	src/formats/*.cpp
	src/render/*.cpp)
add_library(ghg_base STATIC ${GHG_BASE_SOURCES} src/platform/fs.cpp src/platform/mixer.cpp src/platform/data_search.cpp
	src/platform/web_data.cpp)
target_include_directories(ghg_base PUBLIC src)
target_compile_definitions(ghg_base PUBLIC GHG_VERSION="${PROJECT_VERSION}")
target_link_libraries(ghg_base PUBLIC Threads::Threads)
if(WIN32)
	target_link_libraries(ghg_base PUBLIC shell32 ole32) # the folder dialog
endif()
if(GHG_SANITIZE)
	# stb_image_write's JPEG encoder shifts negative values (harmless on every target)
	set_source_files_properties(src/formats/image.cpp PROPERTIES COMPILE_OPTIONS -fno-sanitize=shift)
endif()

# Unit tests (no game data, no SDL): gearhead-tests [FILTER]. The game's code is linked with the null platform.
file(GLOB GHG_TEST_SOURCES CONFIGURE_DEPENDS tests/unit/*.cpp)
file(GLOB GHG_GAME_SOURCES CONFIGURE_DEPENDS src/game/*.cpp)
add_executable(gearhead-tests ${GHG_TEST_SOURCES} ${GHG_GAME_SOURCES} src/platform/null_platform.cpp)
target_link_libraries(gearhead-tests PRIVATE ghg_base)

# The game: GHG_PLATFORM sdl2 (default) or null (no window, input or sound: automated runs and
# measurements on toolchains without SDL2)
set(GHG_PLATFORM "sdl2" CACHE STRING "Platform layer of the game: sdl2, sdl12 (SDL 1.2: the Miyoo Mini) or null")
option(GHG_SDL12_MIYOO "SDL 1.2: the keys are the Miyoo Mini's buttons (a game controller without sticks)" OFF)
# The GPU renderer of the 3D views is part of the desktop builds (macOS, Windows, Linux on x86_64)
# and of the browser's (WebGL); the handhelds (Linux on ARM, SDL 1.2) and the null platform go without it
set(_ghg_gles2_default OFF)
if(GHG_WITH_SDL AND GHG_PLATFORM STREQUAL "sdl2" AND (APPLE OR WIN32 OR EMSCRIPTEN OR CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$"))
	set(_ghg_gles2_default ON)
endif()
option(GHG_GLES2 "Build the GPU renderer of the 3D views (OpenGL ES 2.0 level, setting renderer; docs/GLES2.md)" ${_ghg_gles2_default})
if(GHG_WITH_SDL OR GHG_PLATFORM STREQUAL "null" OR GHG_PLATFORM STREQUAL "sdl12")
	add_executable(gearhead-garage src/main.cpp ${GHG_GAME_SOURCES} src/platform/hello.cpp)
	target_link_libraries(gearhead-garage PRIVATE ghg_base)
	# Windows: a window program (no console of its own; main() takes the one it was started from)
	set_target_properties(gearhead-garage PROPERTIES WIN32_EXECUTABLE ON)
endif()
if(GHG_PLATFORM STREQUAL "null")
	target_sources(gearhead-garage PRIVATE src/platform/null_platform.cpp)
	target_compile_definitions(gearhead-garage PRIVATE GHG_PLATFORM_NULL)
elseif(GHG_PLATFORM STREQUAL "sdl12")
	find_package(SDL REQUIRED)
	target_sources(gearhead-garage PRIVATE src/platform/sdl12_platform.cpp)
	target_include_directories(gearhead-garage PRIVATE ${SDL_INCLUDE_DIR})
	target_link_libraries(gearhead-garage PRIVATE ${SDL_LIBRARY})
	target_compile_definitions(gearhead-garage PRIVATE GHG_PLATFORM_SDL12)
	if(GHG_SDL12_MIYOO)
		target_compile_definitions(gearhead-garage PRIVATE GHG_SDL12_MIYOO)
	endif()
elseif(GHG_WITH_SDL)
	include(cmake/sdl2.cmake)
	target_sources(gearhead-garage PRIVATE src/platform/sdl2_platform.cpp)
	target_compile_definitions(gearhead-garage PRIVATE GHG_PLATFORM_SDL2)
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

# The GPU renderer: the device in render/gles2 (GL loaded at run time) and a context of its own,
# CGL on macOS (no SDL needed, also on the null platform), a hidden SDL window elsewhere
if(GHG_GLES2 AND TARGET gearhead-garage)
	target_sources(gearhead-garage PRIVATE src/render/gles2/gles2_device.cpp)
	target_compile_definitions(gearhead-garage PRIVATE GHG_GLES2)
	# GHG_GLES2_SDL_CONTEXT=ON: the SDL context on macOS too (a test of the other platforms' code)
	if(EMSCRIPTEN)
		# WebGL 2 (else 1) on a canvas of its own; GL looked up by name like elsewhere
		target_sources(gearhead-garage PRIVATE src/platform/gl_context_web.cpp)
		target_link_options(gearhead-garage PRIVATE -sMAX_WEBGL_VERSION=2 -sGL_ENABLE_GET_PROC_ADDRESS=1)
	elseif(APPLE AND NOT GHG_GLES2_SDL_CONTEXT)
		target_sources(gearhead-garage PRIVATE src/platform/gl_context_cgl.cpp)
		target_link_libraries(gearhead-garage PRIVATE "-framework OpenGL")
	elseif(GHG_PLATFORM STREQUAL "sdl2")
		target_sources(gearhead-garage PRIVATE src/platform/gl_context_sdl2.cpp)
	else()
		message(FATAL_ERROR "GHG_GLES2 needs SDL2 (or macOS) for its GL context")
	endif()
endif()
# WebAssembly (docs/WEB.md): the SDL2 platform is the browser version; the null platform, the unit
# tests and the toolchain check run in Node on the host's files (the tests and the automation
# scripts: tools/web_tests.sh). One thread (Core::kThreads): no cross-origin isolation needed.
if(EMSCRIPTEN)
	set(_ghg_node_targets cxx-check gearhead-tests)
	if(TARGET gearhead-garage AND NOT GHG_PLATFORM STREQUAL "sdl2")
		list(APPEND _ghg_node_targets gearhead-garage)
	endif()
	foreach(t ${_ghg_node_targets})
		target_link_options(${t} PRIVATE -sENVIRONMENT=node -sNODERAWFS=1 -sEXIT_RUNTIME=1 -sALLOW_MEMORY_GROWTH=1
		                    -sSTACK_SIZE=1048576)
	endforeach()
	if(TARGET gearhead-garage AND GHG_PLATFORM STREQUAL "sdl2")
		# Asyncify: the game's loops (and later its file reads) wait by giving the browser its
		# turn; the page starts main() (callMain) after the click that allows sound
		target_sources(gearhead-garage PRIVATE src/platform/web_page.cpp)
		target_link_options(gearhead-garage PRIVATE -sENVIRONMENT=web -sASYNCIFY -sASYNCIFY_STACK_SIZE=131072
		                    -sSTACK_SIZE=1048576 -sINITIAL_MEMORY=67108864 -sALLOW_MEMORY_GROWTH=1 -sFORCE_FILESYSTEM=1
		                    -sINVOKE_RUN=0 -sEXPORTED_RUNTIME_METHODS=callMain,FS -lidbfs.js)
		# The page (its data loader, its saves, its service worker and web manifest), next to the
		# program, with the icons of the project's web page
		set(_ghg_page_files)
		foreach(f web/index.html web/data.js web/saves.js web/sw.js web/manifest.webmanifest
		          site/icon-192.png site/icon-512.png site/apple-touch-icon.png site/favicon.svg)
			get_filename_component(_name ${f} NAME)
			add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${_name}
				COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_SOURCE_DIR}/${f} ${CMAKE_CURRENT_BINARY_DIR}/${_name}
				DEPENDS ${CMAKE_SOURCE_DIR}/${f})
			list(APPEND _ghg_page_files ${CMAKE_CURRENT_BINARY_DIR}/${_name})
		endforeach()
		add_custom_target(web-page ALL DEPENDS ${_ghg_page_files})
		add_dependencies(gearhead-garage web-page)
		# Local tests only, never to be published: an installed game packed into gearhead-garage.data
		# and found at /data, for a page without a manifest (the browser version fetches the CD's
		# data1.cab instead: web/data.js)
		set(GHG_WEB_DATA "" CACHE PATH "WebAssembly, local tests only: the installed game to pack next to the page")
		if(GHG_WEB_DATA)
			target_link_options(gearhead-garage PRIVATE "SHELL:--preload-file ${GHG_WEB_DATA}/Data@/data/Data"
			                    "SHELL:--preload-file ${GHG_WEB_DATA}/ghg.exe@/data/ghg.exe")
		endif()
	endif()
endif()

# The GPU against the rasteriser in the unit tests where a context needs no window (macOS)
if(GHG_GLES2 AND APPLE AND NOT GHG_GLES2_SDL_CONTEXT)
	target_sources(gearhead-tests PRIVATE tests/gles2/test_gles2.cpp src/render/gles2/gles2_device.cpp src/platform/gl_context_cgl.cpp)
	target_include_directories(gearhead-tests PRIVATE tests/unit)
	target_link_libraries(gearhead-tests PRIVATE "-framework OpenGL")
endif()
