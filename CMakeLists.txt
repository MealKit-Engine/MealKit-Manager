# MealKit Manager: a hub app that gathers and opens MealKit projects, engines, and tools (SDL3 + Dear ImGui, same framework as the MkAudio tool).
# Doesn't link the engine: connects to the engine/editor/tools only through files (mealkit.project, user folder lists, mealkit-tool.txt) and command lines.
#   build.bat                 (Windows: vcvars64 + Ninja, build\windows\bin\MealKitManager.exe, including tests)
#   cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/linux && ctest --test-dir build/linux   (build/<os>: windows, linux, macos)
#   cmake --install build --prefix "%LOCALAPPDATA%\MealKit\manager"   (the editor launches this when opened without a project)
cmake_minimum_required(VERSION 3.25)
project(MealKitManager VERSION 0.7.0 LANGUAGES C CXX)

# SDL3 (static, without tests/examples)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/SDL EXCLUDE_FROM_ALL)

set(imgui_dir ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
add_library(mkmanager_imgui STATIC
    ${imgui_dir}/imgui.cpp ${imgui_dir}/imgui_draw.cpp ${imgui_dir}/imgui_tables.cpp ${imgui_dir}/imgui_widgets.cpp
    ${imgui_dir}/backends/imgui_impl_sdl3.cpp ${imgui_dir}/backends/imgui_impl_sdlrenderer3.cpp)
target_include_directories(mkmanager_imgui PUBLIC ${imgui_dir} ${imgui_dir}/backends)
target_link_libraries(mkmanager_imgui PUBLIC SDL3::SDL3-static)

# Tool contract (MealKit-Contract, copied into third_party/mkcontract with that repo's tools/vendor.ps1): user folder, lists, tool manifests, module list
set(MKCONTRACT_BUILD_TESTS OFF)
add_subdirectory(third_party/mkcontract)

# Tool kit (MkKit, copied into third_party/mkkit with that repo's tools/vendor.ps1): look, widgets, language, window shell
set(MKKIT_IMGUI_TARGET mkmanager_imgui)
set(MKKIT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mkkit" CACHE PATH "MkKit sources (a checkout while working on both)")
add_subdirectory(${MKKIT_DIR} ${CMAKE_CURRENT_BINARY_DIR}/mkkit)

# Data layer (no window, used by tests)
add_library(mkmanager_core STATIC src/Catalog.h src/Catalog.cpp src/DesktopEntries.h src/DesktopEntries.cpp src/Strings.h src/Strings.cpp src/Sync.h src/Sync.cpp src/Lfs.h src/Lfs.cpp src/History.h src/History.cpp src/Share.h src/Share.cpp)
target_include_directories(mkmanager_core PUBLIC src)
target_link_libraries(mkmanager_core PUBLIC mkcontract mkkit_strings)
target_compile_features(mkmanager_core PUBLIC cxx_std_20)

add_executable(MealKitManager WIN32 src/main.cpp src/App.h src/AppShared.h src/App.cpp src/AppProjects.cpp src/AppTools.cpp src/AppMods.cpp src/AppNewProject.cpp src/AppSettings.cpp src/Job.h src/Job.cpp src/Sync.h src/SyncGlue.h src/SyncGlue.cpp src/AppSync.cpp src/ImageFile.h src/ImageFile.cpp)
target_link_libraries(MealKitManager PRIVATE mkmanager_core mkmanager_imgui mkkit_sdl_app SDL3::SDL3-static)
target_compile_definitions(MealKitManager PRIVATE MKMANAGER_VERSION="${PROJECT_VERSION}")

foreach(target mkmanager_core MealKitManager)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endforeach()
if(MSVC)
    target_compile_options(mkmanager_imgui PRIVATE /utf-8)
endif()

set_target_properties(MealKitManager PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
foreach(config Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER ${config} upper)
    set_target_properties(MealKitManager PROPERTIES RUNTIME_OUTPUT_DIRECTORY_${upper} ${CMAKE_BINARY_DIR}/bin)
endforeach()

enable_testing()
add_executable(mkmanager_tests tests/CatalogTests.cpp)
target_link_libraries(mkmanager_tests PRIVATE mkmanager_core)
target_compile_definitions(mkmanager_tests PRIVATE MKMANAGER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
if(MSVC)
    target_compile_options(mkmanager_tests PRIVATE /W4 /permissive- /utf-8)
    target_compile_definitions(mkmanager_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
add_test(NAME mkmanager_tests COMMAND mkmanager_tests)

install(TARGETS MealKitManager RUNTIME DESTINATION .)
# Icon font (engine docs/TOOL_DESIGN.md section 2): read from beside the executable, so it is copied there and installed with it
add_custom_command(TARGET MealKitManager POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/fluent-icons/FluentSystemIcons-Regular.ttf $<TARGET_FILE_DIR:MealKitManager>)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/third_party/fluent-icons/FluentSystemIcons-Regular.ttf DESTINATION .)
# UI font (Pretendard), read from beside the icon font
add_custom_command(TARGET MealKitManager POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/pretendard/Pretendard-Regular.ttf
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/pretendard/Pretendard-SemiBold.ttf $<TARGET_FILE_DIR:MealKitManager>)
install(FILES
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/pretendard/Pretendard-Regular.ttf
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/pretendard/Pretendard-SemiBold.ttf DESTINATION .)
# Engine installer the [Engines] tab runs (beside the exe in the build too, so build\<os>\bin works the same)
add_custom_command(TARGET MealKitManager POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_CURRENT_SOURCE_DIR}/scripts/install.ps1 $<TARGET_FILE_DIR:MealKitManager>)
install(FILES scripts/install.ps1 DESTINATION .)
if(UNIX AND NOT APPLE)
    add_custom_command(TARGET MealKitManager POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/res/MealKitManager.png $<TARGET_FILE_DIR:MealKitManager>)
    install(FILES res/MealKitManager.png DESTINATION .) # Icon= of the .desktop entry (install.ps1 shortcuts)
endif()

if(WIN32)
    target_sources(MealKitManager PRIVATE res/MealKitManager.rc) # app icon (engine docs/TOOL_DESIGN.md section 5)
    # rc.exe reports no dependencies: without this a regenerated icon never reaches the exe
    set_source_files_properties(res/MealKitManager.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/MealKitManager.ico")
endif()
