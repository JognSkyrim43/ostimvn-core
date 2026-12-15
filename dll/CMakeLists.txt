cmake_minimum_required(VERSION 3.21)

# OStimVN.dll - SKSE plugin (CommonLibSSE-NG, alandtse ng), one DLL for SE + AE + VR.
# Third-party code: CommonLibSSE-NG (extern/commonlibsse-ng, a pinned git submodule), MagelightUI_API.h
# (extern/magelight, vendored) and the vcpkg packages of vcpkg.json. Any of them can live elsewhere on a machine:
# each path below is, in order, a -D cache value, an environment variable, a key of the git-ignored
# local.config.json at the repo root (else the one a folder up; copy local.config.example.json; tools/config.ps1 reads the same), then the default. Paths are relative to the repo root.
# Build with build.cmd (tools/build.ps1 wraps it).

# ---- machine config (before project(): the vcpkg toolchain reads VCPKG_* when project() runs)
get_filename_component(OSV_REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)   # core/
get_filename_component(_osv_up "${OSV_REPO_ROOT}/.." ABSOLUTE)
set(_osv_cfg_file "$ENV{OSV_CONFIG}")
if(NOT _osv_cfg_file)
	set(_osv_cfg_file "${OSV_REPO_ROOT}/local.config.json")
	if(NOT EXISTS "${_osv_cfg_file}")
		set(_osv_cfg_file "${_osv_up}/local.config.json")
	endif()
endif()
set(_osv_cfg "")
if(EXISTS "${_osv_cfg_file}")
	file(READ "${_osv_cfg_file}" _osv_cfg)
endif()
# osv_setting(<var> <json key> <env var> <default>): -D value, else env var, else local.config.json, else default
function(osv_setting var key envvar default)
	if(DEFINED ${var} AND NOT "${${var}}" STREQUAL "")
		return()
	endif()
	set(v "$ENV{${envvar}}")
	if(v STREQUAL "" AND NOT _osv_cfg STREQUAL "")
		string(JSON v ERROR_VARIABLE err GET "${_osv_cfg}" "${key}")
		if(err OR v MATCHES "-NOTFOUND$")
			set(v "")
		endif()
	endif()
	if(v STREQUAL "")
		set(v "${default}")
	endif()
	file(TO_CMAKE_PATH "${v}" v)
	set(${var} "${v}" PARENT_SCOPE)
endfunction()

osv_setting(OSV_BUILD_DIR buildDir OSV_BUILD "")
if(OSV_BUILD_DIR)
	set(_def_commonlib "${OSV_BUILD_DIR}/commonlibsse-ng")
	set(_def_installed "${OSV_BUILD_DIR}/vcpkg_installed")
else()
	set(_def_commonlib "${OSV_REPO_ROOT}/extern/commonlibsse-ng")
	set(_def_installed "")
endif()
osv_setting(OSV_COMMONLIB_DIR commonlib OSV_COMMONLIB "${_def_commonlib}")
osv_setting(OSV_MAGELIGHT_INCLUDE magelightInclude OSV_MAGELIGHT "${OSV_REPO_ROOT}/extern/magelight")
osv_setting(OSV_VCPKG_ROOT vcpkgRoot OSV_VCPKG_ROOT "$ENV{VCPKG_ROOT}")
osv_setting(OSV_VCPKG_INSTALLED vcpkgInstalled OSV_VCPKG_INSTALLED "${_def_installed}")
osv_setting(OSV_HDE64_SRC hde64Src OSV_HDE64_SRC "")
osv_setting(OSV_OFFLINE offline OSV_OFFLINE "OFF")
set(OSV_COMMONLIB_DIR "${OSV_COMMONLIB_DIR}" CACHE PATH "CommonLibSSE-NG checkout (branch ng)")
set(OSV_MAGELIGHT_INCLUDE "${OSV_MAGELIGHT_INCLUDE}" CACHE PATH "Folder holding MagelightUI_API.h")

if(NOT CMAKE_TOOLCHAIN_FILE AND OSV_VCPKG_ROOT AND EXISTS "${OSV_VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
	set(CMAKE_TOOLCHAIN_FILE "${OSV_VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE FILEPATH "")
endif()
if(NOT VCPKG_TARGET_TRIPLET)
	set(VCPKG_TARGET_TRIPLET x64-windows-static-md CACHE STRING "")
endif()
if(OSV_VCPKG_INSTALLED AND NOT VCPKG_INSTALLED_DIR)
	set(VCPKG_INSTALLED_DIR "${OSV_VCPKG_INSTALLED}" CACHE PATH "")
endif()
# offline: never download. vcpkg uses only what is already installed in VCPKG_INSTALLED_DIR, FetchContent
# (CommonLib's hde64) only OSV_HDE64_SRC. A missing package then fails the configure instead of fetching it.
if(OSV_OFFLINE MATCHES "^(1|ON|on|TRUE|true|YES|yes)$")
	set(VCPKG_MANIFEST_INSTALL OFF CACHE BOOL "" FORCE)
	set(FETCHCONTENT_FULLY_DISCONNECTED ON CACHE BOOL "" FORCE)
	if(NOT OSV_HDE64_SRC)
		message(FATAL_ERROR "offline build: set hde64Src (OSV_HDE64_SRC) to a MinHook v1.3.4 checkout; CommonLib would clone it")
	endif()
endif()
if(OSV_HDE64_SRC)
	set(FETCHCONTENT_SOURCE_DIR_HDE64 "${OSV_HDE64_SRC}" CACHE PATH "" FORCE)
endif()

# the mod version: the VERSION file at the repo root, the one place it is set (tools/release.ps1,
# stage.ps1 and the MCM read it)
set(_osv_version_file "${OSV_REPO_ROOT}/VERSION")
if(NOT EXISTS "${_osv_version_file}")
	set(_osv_version_file "${_osv_up}/VERSION")
endif()
file(READ "${_osv_version_file}" OSV_VERSION)
string(STRIP "${OSV_VERSION}" OSV_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_osv_version_file}")   # a new VERSION reconfigures

project(OStimVN VERSION ${OSV_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

if(NOT EXISTS "${OSV_COMMONLIB_DIR}/CMakeLists.txt")
	message(FATAL_ERROR "CommonLibSSE-NG not found at ${OSV_COMMONLIB_DIR} (powershell -File tools/get-commonlib.ps1, or set commonlib in local.config.json)")
endif()
if(NOT EXISTS "${OSV_MAGELIGHT_INCLUDE}/MagelightUI_API.h")
	message(FATAL_ERROR "MagelightUI_API.h not found in ${OSV_MAGELIGHT_INCLUDE}")
endif()

# No build-machine paths in the binary: trim the source roots from __FILE__ / std::source_location (MSVC
# /d1trimfile, applied to CommonLib too, so it is set before add_subdirectory) and record only the pdb's file name.
if(MSVC)
	foreach(_dir "${OSV_REPO_ROOT}" "${OSV_COMMONLIB_DIR}" "${OSV_MAGELIGHT_INCLUDE}" "${CMAKE_BINARY_DIR}" "${VCPKG_INSTALLED_DIR}" "${OSV_HDE64_SRC}")
		if(_dir)
			# with a trailing backslash; a path with spaces is quoted on the command line, where \" would escape the quote
			if(_dir MATCHES " ")
				file(TO_NATIVE_PATH "${_dir}" _native)
			else()
				file(TO_NATIVE_PATH "${_dir}/" _native)
			endif()
			add_compile_options("/d1trimfile:${_native}")
		endif()
	endforeach()
	add_link_options("/PDBALTPATH:%_PDB%")
endif()

set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR ON CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)

add_subdirectory("${OSV_COMMONLIB_DIR}" CommonLibSSE EXCLUDE_FROM_ALL)
if(NOT COMMAND add_commonlibsse_plugin)
	include("${OSV_COMMONLIB_DIR}/cmake/CommonLibSSE.cmake")
endif()

find_package(nlohmann_json CONFIG REQUIRED)
find_package(httplib CONFIG REQUIRED)   # cpp-httplib (MIT), header-only: the local web server (Web.cpp)
find_package(xbyak CONFIG REQUIRED)

add_commonlibsse_plugin(${PROJECT_NAME}
	NAME "OStimVN"
	AUTHOR "JognSkyrim43"
	SOURCES
		src/main.cpp
		src/Settings.cpp
		src/ReviewNotes.cpp
		src/View.cpp
		src/Scene.cpp
		src/SceneActors.cpp
		src/SceneNavigate.cpp
		src/SceneStart.cpp
		src/SceneSeat.cpp
		src/SeatChair.cpp
		src/SceneSwap.cpp
		src/SceneWatch.cpp
		src/Bystanders.cpp
		src/Climax.cpp
		src/ToyGuard.cpp
		src/Camera.cpp
		src/Pov.cpp
		src/Framing.cpp
		src/Depth.cpp
		src/LoadGuard.cpp
		src/EndPlacement.cpp
		src/Warmth.cpp
		src/Dispatcher.cpp
		src/Test.cpp
		src/Characters.cpp
		src/Web.cpp
		src/PackLoader.cpp
		src/PackLoad.cpp
		src/Inheritance.cpp
		src/Gates.cpp
		src/Requires.cpp
		src/Seating.cpp
		src/CoSave.cpp
		src/ModEvents.cpp
		src/QuestLoad.cpp
		src/QuestMarkers.cpp
		src/QuestStarts.cpp
		src/QuestState.cpp
		src/Transform.cpp
		src/Summon.cpp
		src/Scenes.cpp
		src/Papyrus.cpp
		src/Mcm.cpp
		src/SkyrimNet.cpp
)

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_compile_definitions(${PROJECT_NAME} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00 OSV_VERSION_STRING="${PROJECT_VERSION}")
target_compile_options(${PROJECT_NAME} PRIVATE /Zc:preprocessor /permissive- /EHsc /utf-8 /W4 /wd4100)
target_include_directories(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/include" "${OSV_MAGELIGHT_INCLUDE}")
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
target_link_libraries(${PROJECT_NAME} PRIVATE nlohmann_json::nlohmann_json httplib::httplib xbyak::xbyak)

# The unit tests of the pure headers (dll/tests/CMakeLists.txt). That project also builds on its own with only
# nlohmann_json, no CommonLib: tools/build.ps1 -Tests.
include(CTest)
if(BUILD_TESTING)
	add_subdirectory(tests)
endif()
