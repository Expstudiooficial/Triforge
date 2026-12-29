cmake_minimum_required(VERSION 3.20)
project(TriForge VERSION 0.9.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Optional X11 native window backend. Headless always builds; without X11
# the X11 backend is a stub that refuses honestly. OpenGL/GLX is dlopened
# at runtime (no GL link dependency), Vulkan loader likewise.
if(NOT ANDROID AND NOT WIN32)
  find_package(X11 QUIET)
endif()
option(TRIFORGE_TEST_EGL_PREVIEW "Test the Android offscreen GLES renderer on Linux" OFF)
if(TRIFORGE_TEST_EGL_PREVIEW)
  set(X11_FOUND FALSE)
endif()
if(X11_FOUND)
  message(STATUS "TriForge: X11 found (${X11_LIBRARIES}), native window + GLX renderer enabled")
  set(TRIFORGE_X11_SOURCE src/X11Window.cpp)
else()
  message(STATUS "TriForge: X11 not found, headless window only")
  set(TRIFORGE_X11_SOURCE src/X11WindowStub.cpp)
endif()

add_library(engine_core
  src/Math.cpp
  src/ECS.cpp
  src/Scene.cpp
  src/Texture.cpp
  src/Renderer.cpp
  src/RHI.cpp
  src/Json.cpp
  src/SceneLoader.cpp
  src/Platform.cpp
  ${TRIFORGE_X11_SOURCE}
  src/Input.cpp
  src/FrameLoop.cpp
  src/CameraController.cpp
  src/VulkanProbe.cpp
  src/GltfLoader.cpp
  src/GlRenderer.cpp
  src/RendererHost.cpp
  src/PlayLoop.cpp
  src/Particles.cpp
  src/Physics.cpp
  src/Audio.cpp
  src/Animation.cpp
  src/Terrain.cpp
  src/Script.cpp
  src/Hud.cpp
  src/Game.cpp
)
target_include_directories(engine_core PUBLIC include)
if(TRIFORGE_TEST_EGL_PREVIEW)
  target_compile_definitions(engine_core PRIVATE TRIFORGE_EGL_PREVIEW=1)
endif()
if(MSVC)
  target_compile_options(engine_core PRIVATE /W4)
else()
  target_compile_options(engine_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(X11_FOUND)
  target_compile_definitions(engine_core PUBLIC ENGINE_HAS_X11=1)
  target_include_directories(engine_core PUBLIC ${X11_INCLUDE_DIR})
  target_link_libraries(engine_core PUBLIC ${X11_LIBRARIES})
endif()
# Vulkan probe and GL renderer dlopen system libraries at runtime; no SDKs linked.
target_link_libraries(engine_core PUBLIC ${CMAKE_DL_LIBS})
if(WIN32)
  target_link_libraries(engine_core PUBLIC opengl32 gdi32 user32)
endif()

add_executable(engine_sample src/main.cpp)
target_link_libraries(engine_sample PRIVATE engine_core)
if(NOT MSVC)
  target_compile_options(engine_sample PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(engine_tests tests/tests.cpp)
target_link_libraries(engine_tests PRIVATE engine_core)
if(NOT MSVC)
  target_compile_options(engine_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
target_compile_definitions(engine_tests PRIVATE
  SAMPLE_SCENE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/samples/sample.tfscene.json"
  SAMPLE_GLTF_PATH="${CMAKE_CURRENT_SOURCE_DIR}/samples/cube.gltf"
  SAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/samples")

enable_testing()
add_test(NAME engine_tests COMMAND engine_tests)

add_executable(ambient_occlusion_tests tests/ambient_occlusion_tests.cpp)
target_link_libraries(ambient_occlusion_tests PRIVATE engine_core)
add_test(NAME ambient_occlusion_tests COMMAND ambient_occlusion_tests)
