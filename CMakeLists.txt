cmake_minimum_required(VERSION 3.16)

# Bump this for every release. The GitHub release tag must match (e.g. v0.1.0),
# because Nexus compares the tag to the version inside the DLL.
project(GW2CleanFeed VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
	message(FATAL_ERROR "GW2CleanFeed is a Windows DLL. Build with MSVC or a MinGW cross compiler.")
endif()

add_library(GW2CleanFeed SHARED
	src/main.cpp
	src/CleanFeed.cpp
	src/CleanFeed.h
	src/PresentHook.cpp
	src/PresentHook.h
)

target_include_directories(GW2CleanFeed PRIVATE include)

target_compile_definitions(GW2CleanFeed PRIVATE
	WIN32_LEAN_AND_MEAN
	NOMINMAX
	UNICODE
	_UNICODE
	CLEANFEED_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
	CLEANFEED_VERSION_MINOR=${PROJECT_VERSION_MINOR}
	CLEANFEED_VERSION_BUILD=${PROJECT_VERSION_PATCH}
	CLEANFEED_VERSION_REVISION=0
)

target_link_libraries(GW2CleanFeed PRIVATE d3d11 dxgi user32 gdi32)

set_target_properties(GW2CleanFeed PROPERTIES PREFIX "" OUTPUT_NAME "GW2CleanFeed")

if(MSVC)
	target_compile_options(GW2CleanFeed PRIVATE /W4 /permissive-)
	set_property(TARGET GW2CleanFeed PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
	target_compile_options(GW2CleanFeed PRIVATE -Wall -Wextra)
	# Static runtime so the DLL doesn't need MinGW DLLs next to it.
	target_link_options(GW2CleanFeed PRIVATE -static -static-libgcc -static-libstdc++)
endif()
