cmake_minimum_required(VERSION 3.24)

project(VengeModManager VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

include(FetchContent)
find_package(OpenGL REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

FetchContent_Declare(
  glfw
  GIT_REPOSITORY https://github.com/glfw/glfw.git
  GIT_TAG 3.4
)
FetchContent_MakeAvailable(glfw)

FetchContent_Declare(
  nlohmann_json
  GIT_REPOSITORY https://github.com/nlohmann/json.git
  GIT_TAG v3.11.3
)
FetchContent_MakeAvailable(nlohmann_json)

FetchContent_Declare(
  glad
  GIT_REPOSITORY https://github.com/Dav1dde/glad.git
  GIT_TAG v2.0.8
)
FetchContent_GetProperties(glad)
if(NOT glad_POPULATED)
  FetchContent_Populate(glad)
  add_subdirectory(${glad_SOURCE_DIR}/cmake ${glad_BINARY_DIR})
endif()
glad_add_library(glad REPRODUCIBLE LOADER API gl:core=3.3)

FetchContent_Declare(
  imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG docking
)
FetchContent_GetProperties(imgui)
if(NOT imgui_POPULATED)
  FetchContent_Populate(imgui)
endif()

add_library(imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_demo.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui PUBLIC
  ${imgui_SOURCE_DIR}
  ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(imgui PUBLIC glfw glad)

set(VMM_RUNTIME_ROOT "${CMAKE_SOURCE_DIR}/runtime")
set(VMM_GENERATED_ROOT "${CMAKE_BINARY_DIR}/generated")
set(VMM_TEXTURE_PACK_FILE "${VMM_GENERATED_ROOT}/base_textures.pack")
set(VMM_TEXTURE_INDEX_FILE "${VMM_GENERATED_ROOT}/base_textures.index.json")
set(VMM_TEXTURE_STATE_FILE "${VMM_GENERATED_ROOT}/base_textures.state.json")
set(VMM_AUDIO_PACK_FILE "${VMM_GENERATED_ROOT}/base_audio.pack")
set(VMM_AUDIO_INDEX_FILE "${VMM_GENERATED_ROOT}/base_audio.index.json")
set(VMM_AUDIO_STATE_FILE "${VMM_GENERATED_ROOT}/base_audio.state.json")
set(VMM_EASY_MODDING_REFS_PACK_FILE "${VMM_GENERATED_ROOT}/easy_modding_refs.pack")
set(VMM_EASY_MODDING_REFS_INDEX_FILE "${VMM_GENERATED_ROOT}/easy_modding_refs.index.json")
set(VMM_RC_FILE "${VMM_GENERATED_ROOT}/embedded_assets.rc")

add_custom_target(generate_catalog ALL
  COMMAND ${Python3_EXECUTABLE}
    "${CMAKE_SOURCE_DIR}/tools/catalog/build_catalog.py"
    --source-root "${CMAKE_SOURCE_DIR}"
    --runtime-root "${VMM_RUNTIME_ROOT}"
  BYPRODUCTS
    "${VMM_RUNTIME_ROOT}/data/catalog.json"
    "${VMM_RUNTIME_ROOT}/data/catalog_summary.txt"
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  COMMENT "Generating Venge runtime catalog"
)

add_custom_target(generate_texture_pack ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${VMM_GENERATED_ROOT}"
  COMMAND ${Python3_EXECUTABLE}
    "${CMAKE_SOURCE_DIR}/tools/catalog/build_texture_pack.py"
    --runtime-root "${VMM_RUNTIME_ROOT}"
    --output-dir "${VMM_GENERATED_ROOT}"
  BYPRODUCTS
    "${VMM_TEXTURE_PACK_FILE}"
    "${VMM_TEXTURE_INDEX_FILE}"
    "${VMM_TEXTURE_STATE_FILE}"
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  COMMENT "Building embedded base texture pack"
)

add_dependencies(generate_texture_pack generate_catalog)

add_custom_target(generate_audio_pack ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${VMM_GENERATED_ROOT}"
  COMMAND ${Python3_EXECUTABLE}
    "${CMAKE_SOURCE_DIR}/tools/catalog/build_audio_pack.py"
    --runtime-root "${VMM_RUNTIME_ROOT}"
    --output-dir "${VMM_GENERATED_ROOT}"
  BYPRODUCTS
    "${VMM_AUDIO_PACK_FILE}"
    "${VMM_AUDIO_INDEX_FILE}"
    "${VMM_AUDIO_STATE_FILE}"
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  COMMENT "Building embedded base audio pack"
)

add_dependencies(generate_audio_pack generate_catalog)

add_custom_target(generate_easy_modding_refs ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${VMM_GENERATED_ROOT}"
  COMMAND ${Python3_EXECUTABLE}
    "${CMAKE_SOURCE_DIR}/tools/catalog/build_easy_modding_refs.py"
    --source-dir "${CMAKE_SOURCE_DIR}/in game pictures"
    --output-dir "${VMM_GENERATED_ROOT}"
  BYPRODUCTS
    "${VMM_EASY_MODDING_REFS_PACK_FILE}"
    "${VMM_EASY_MODDING_REFS_INDEX_FILE}"
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  COMMENT "Building embedded easy modding reference screenshots"
)

configure_file(
  "${CMAKE_SOURCE_DIR}/src/platform/embedded_assets.rc.in"
  "${VMM_RC_FILE}"
  @ONLY
)

add_executable(VengeModManager WIN32
  src/main.cpp
  src/core/app.cpp
  src/core/app_deploy.cpp
  src/core/app_imaging.cpp
  src/core/app_imports.cpp
  src/core/base_asset_store.cpp
  src/platform/dialogs.cpp
  "${VMM_RC_FILE}"
)

add_dependencies(VengeModManager generate_easy_modding_refs)
add_dependencies(VengeModManager generate_audio_pack)

set_target_properties(VengeModManager PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

target_include_directories(VengeModManager PRIVATE
  src
  src/core
  src/platform
  "${CMAKE_BINARY_DIR}/generated"
)

target_link_libraries(VengeModManager PRIVATE
  bcrypt
  gdiplus
  imgui
  nlohmann_json::nlohmann_json
  ole32
  OpenGL::GL
  shell32
  shlwapi
  windowscodecs
  winmm
)

add_dependencies(VengeModManager generate_texture_pack)

target_compile_definitions(VengeModManager PRIVATE
  GLFW_INCLUDE_NONE
  NOMINMAX
  UNICODE
  _UNICODE
)

add_custom_command(TARGET VengeModManager POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E rm -rf
    "$<TARGET_FILE_DIR:VengeModManager>/assets"
  COMMAND ${CMAKE_COMMAND} -E rm -rf
    "$<TARGET_FILE_DIR:VengeModManager>/data"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${VMM_RUNTIME_ROOT}/assets"
    "$<TARGET_FILE_DIR:VengeModManager>/assets"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${VMM_RUNTIME_ROOT}/data"
    "$<TARGET_FILE_DIR:VengeModManager>/data"
  COMMENT "Copying runtime assets and data next to the executable"
)
