cmake_minimum_required(VERSION 3.21)

# OStim VN's native unit tests: the pure headers of dll/src (no CommonLibSSE-NG, no game). Builds on its own with only
# nlohmann_json (vcpkg's, or any found through CMAKE_PREFIX_PATH; else FetchContent unless offline):
#   tools\build.ps1 -Tests      configure out\build-tests, build every test, run ctest
# dll/CMakeLists.txt adds this folder too, so the DLL's build folder has the same tests. A new test is one osv_test line.
project(osv-core-tests LANGUAGES CXX)

if(NOT TARGET nlohmann_json::nlohmann_json)
	find_package(nlohmann_json CONFIG QUIET)
	if(NOT nlohmann_json_FOUND)
		include(FetchContent)
		FetchContent_Declare(nlohmann_json URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz)
		FetchContent_MakeAvailable(nlohmann_json)
	endif()
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()

set(_osv_src "${CMAKE_CURRENT_LIST_DIR}/../src")
set(_osv_tests "")
# osv_test(<test name> <target> <source> [JSON] [UTF8])
function(osv_test name target source)
	add_executable(${target} "${CMAKE_CURRENT_LIST_DIR}/${source}")
	target_include_directories(${target} PRIVATE "${_osv_src}")
	if("JSON" IN_LIST ARGN)
		target_link_libraries(${target} PRIVATE nlohmann_json::nlohmann_json)
	endif()
	if("UTF8" IN_LIST ARGN AND MSVC)
		target_compile_options(${target} PRIVATE /utf-8)
	endif()
	add_test(NAME ${name} COMMAND ${target})
	set(_osv_tests ${_osv_tests} ${target} PARENT_SCOPE)
endfunction()

osv_test(bystanders osv-bystander-test Bystanders.cpp)
osv_test(scene-fallback osv-scene-fallback-test SceneFallback.cpp)
osv_test(furniture-fit osv-furniture-fit-test FurnitureFit.cpp)
osv_test(pose-class osv-pose-class-test PoseClass.cpp)
osv_test(id-index osv-id-index-test IdIndex.cpp)
osv_test(quest-follow osv-quest-follow-test QuestFollow.cpp JSON)
osv_test(run-result osv-run-result-test RunResult.cpp JSON)
osv_test(quest-resync osv-quest-resync-test QuestResync.cpp)
osv_test(overlay-language osv-overlay-language-test OverlayLanguage.cpp UTF8)
osv_test(start-guard osv-start-guard-test StartGuard.cpp)
osv_test(scene-end osv-scene-end-test SceneEnd.cpp)
osv_test(quest-event-queue osv-quest-event-queue-test QuestEventQueue.cpp)
osv_test(form-ref osv-form-ref-test FormRef.cpp)
osv_test(memory osv-memory-test Memory.cpp JSON UTF8)
osv_test(summon-spec osv-summon-spec-test SummonSpec.cpp JSON)
osv_test(swap-plan osv-swap-plan-test SwapPlan.cpp)
osv_test(camera-zoom osv-camera-zoom-test CameraZoom.cpp)
osv_test(destination-route osv-destination-route-test DestinationRoute.cpp)
osv_test(key-codes osv-key-codes-test KeyCodes.cpp)

# The offline core harness (CoreCli.cpp): the DLL's own pack loading and `requires` gates (src/PackLoad.cpp,
# src/Requires.cpp) on the fixtures in spec/fixtures/harness/, compared with the golden files there. The Studio's
# checker reads the same fixtures (ostimvn-studio's tools/test-core-fixtures.js).
set(_osv_fixtures "${CMAKE_CURRENT_LIST_DIR}/../../spec/fixtures/harness")
add_executable(osv-core-cli CoreCli.cpp "${_osv_src}/PackLoad.cpp" "${_osv_src}/Requires.cpp")
target_include_directories(osv-core-cli PRIVATE "${_osv_src}")
target_link_libraries(osv-core-cli PRIVATE nlohmann_json::nlohmann_json)
if(MSVC)
	target_compile_options(osv-core-cli PRIVATE /utf-8)
endif()
add_test(NAME core-load COMMAND osv-core-cli load "${_osv_fixtures}/packs" --expect "${_osv_fixtures}/expected/load.json")
add_test(NAME core-gates COMMAND osv-core-cli gate "${_osv_fixtures}/gates.json" --expect "${_osv_fixtures}/expected/gates.json")
add_test(NAME core-spec COMMAND osv-core-cli spec "${CMAKE_CURRENT_LIST_DIR}/../../spec")
list(APPEND _osv_tests osv-core-cli)

# one target that builds them all (the DLL's build folder: cmake --build <dir> --target osv-core-tests)
add_custom_target(osv-core-tests DEPENDS ${_osv_tests})
