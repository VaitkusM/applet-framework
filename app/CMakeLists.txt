# af — the application layer: window, Dear ImGui, renderer, scene, scripting.

af_gui_deps()   # stb, GLFW (desktop), Dear ImGui sources; see cmake/AfDeps.cmake

# Dear ImGui is compiled into its own target so that its warnings stay out of
# ours and applets can include <imgui.h> directly.
add_library(af_imgui STATIC
  ${af_imgui_SOURCE_DIR}/imgui.cpp
  ${af_imgui_SOURCE_DIR}/imgui_draw.cpp
  ${af_imgui_SOURCE_DIR}/imgui_tables.cpp
  ${af_imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${af_imgui_SOURCE_DIR}/imgui_demo.cpp
  ${af_imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${af_imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(af_imgui SYSTEM PUBLIC
  ${af_imgui_SOURCE_DIR} ${af_imgui_SOURCE_DIR}/backends)
target_link_libraries(af_imgui PUBLIC af_flags)
if(EMSCRIPTEN)
  # GLFW for the browser: Emscripten's contrib port (HiDPI, canvas resizing,
  # clipboard).  The option is needed when compiling (headers) and linking.
  set(AF_GLFW_PORT "--use-port=contrib.glfw3:disableJoystick=true:disableMultiWindow=true:disableWarning=true")
  target_compile_options(af_imgui PUBLIC ${AF_GLFW_PORT})
  target_link_options(af_imgui PUBLIC ${AF_GLFW_PORT})
else()
  target_link_libraries(af_imgui PUBLIC glfw)
endif()

add_library(af STATIC
  src/app.cc
  src/app_commands.cc
  src/commands.cc
  src/edit.cc
  src/gpu.cc
  src/i18n.cc
  src/i18n_hu.cc
  src/image.cc
  src/panels.cc
  src/platform_common.cc
  src/renderer.cc
  src/scene.cc
  src/stb_impl.cc
  src/view.cc)
target_include_directories(af PUBLIC include)
target_include_directories(af SYSTEM PRIVATE ${af_stb_SOURCE_DIR})
target_link_libraries(af PUBLIC af_geom af_imgui nlohmann_json::nlohmann_json)
af_enable_warnings(af)
af_embed_asset(af environment_png assets/environment.png)
af_embed_asset(af text_font assets/DejaVuSans-subset.ttf)
# stb is third-party code compiled in one of our translation units.
set_source_files_properties(src/stb_impl.cc PROPERTIES COMPILE_OPTIONS "-w")

if(EMSCRIPTEN)
  target_sources(af PRIVATE src/platform_web.cc)
else()
  target_sources(af PRIVATE src/platform_native.cc third_party/glad/src/gl.c)
  target_include_directories(af SYSTEM PUBLIC third_party/glad/include)
  set_source_files_properties(third_party/glad/src/gl.c PROPERTIES COMPILE_OPTIONS "-w")
  if(APPLE)
    # Apple deprecated OpenGL but still ships 4.1; silence the notices.
    target_compile_definitions(af PUBLIC GL_SILENCE_DEPRECATION)
  endif()
endif()

# Unit tests of the parts that need no window: script commands and view maths.
if(AF_BUILD_TESTS)
  add_executable(af_tests tests/main.cc tests/test_commands.cc tests/test_i18n.cc tests/test_image.cc
                          tests/test_platform.cc tests/test_scene.cc tests/test_view.cc)
  target_link_libraries(af_tests PRIVATE af doctest::doctest)
  af_enable_warnings(af_tests)
  # (Read by the desktop build only; under node there is no such directory.)
  target_compile_definitions(af_tests PRIVATE AF_TEST_FIXTURES="${AF_ROOT}/tools/fixtures")
  if(EMSCRIPTEN)
    # Run by node under ctest; nothing here touches the canvas.
    target_link_options(af_tests PRIVATE -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH)
  endif()
  add_test(NAME af COMMAND af_tests)
endif()
