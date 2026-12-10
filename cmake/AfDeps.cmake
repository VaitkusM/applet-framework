# AfDeps.cmake — third-party dependencies of the framework.
#
# Everything is fetched at configure time as a pinned release archive, so an
# applet that vendors the framework as a submodule never needs a recursive
# clone.  None of the upstream CMake projects are run (except GLFW on desktop):
# each dependency is wrapped in a small target defined here, which keeps
# configure times short and the build identical for Emscripten and desktop.
#
# A consumer may predefine any of the targets below (for example
# `Eigen3::Eigen`, to share one Eigen with other libraries); a target that
# already exists is left alone.

include_guard(GLOBAL)
include(FetchContent)

# Pinned versions — bump here, nowhere else.
set(AF_EIGEN_VERSION   3.4.1)
set(AF_IMGUI_VERSION   v1.92.9b-docking)
set(AF_GLFW_VERSION    3.4)
set(AF_DOCTEST_VERSION v2.5.3)
set(AF_JSON_VERSION    v3.12.0)
set(AF_STB_COMMIT      6b5799bae8a1fe3792691ef4b72ae26434c3e799)

# Download and unpack `url` as `name` without running its CMakeLists.txt.
# Sets <name>_SOURCE_DIR in the caller's scope.
function(af_fetch_sources name url)
  FetchContent_Declare(${name}
    URL ${url}
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
    SOURCE_SUBDIR _af_do_not_configure_)   # non-existent dir: skip upstream CMake
  FetchContent_MakeAvailable(${name})
  set(${name}_SOURCE_DIR ${${name}_SOURCE_DIR} PARENT_SCOPE)
endfunction()

# --- Eigen: linear algebra (header-only) -------------------------------------
if(NOT TARGET Eigen3::Eigen)
  af_fetch_sources(af_eigen
    https://gitlab.com/libeigen/eigen/-/archive/${AF_EIGEN_VERSION}/eigen-${AF_EIGEN_VERSION}.tar.gz)
  add_library(af_eigen INTERFACE)
  target_include_directories(af_eigen SYSTEM INTERFACE ${af_eigen_SOURCE_DIR})
  # MPL2-only keeps the LGPL parts of Eigen out of every build.
  target_compile_definitions(af_eigen INTERFACE EIGEN_MPL2_ONLY)
  add_library(Eigen3::Eigen ALIAS af_eigen)
endif()

# --- nlohmann/json: arguments and replies of script commands ------------------
if(NOT TARGET nlohmann_json::nlohmann_json)
  af_fetch_sources(af_json
    https://github.com/nlohmann/json/releases/download/${AF_JSON_VERSION}/include.zip)
  add_library(af_json INTERFACE)
  target_include_directories(af_json SYSTEM INTERFACE ${af_json_SOURCE_DIR}/single_include)
  add_library(nlohmann_json::nlohmann_json ALIAS af_json)
endif()

# --- doctest: unit tests -----------------------------------------------------
if(NOT TARGET doctest::doctest)
  af_fetch_sources(af_doctest
    https://github.com/doctest/doctest/archive/refs/tags/${AF_DOCTEST_VERSION}.tar.gz)
  add_library(af_doctest INTERFACE)
  target_include_directories(af_doctest SYSTEM INTERFACE ${af_doctest_SOURCE_DIR}/doctest)
  add_library(doctest::doctest ALIAS af_doctest)
endif()

# The remaining dependencies are only needed by the GUI library (`af`).
# af_gui_deps() is called from app/CMakeLists.txt so that a consumer who only
# wants the numerical kernel (`af_geom`) fetches nothing else.
macro(af_gui_deps)
  # --- stb: PNG decode (textures) and encode (screenshots) -------------------
  af_fetch_sources(af_stb
    https://github.com/nothings/stb/archive/${AF_STB_COMMIT}.tar.gz)

  # --- GLFW: window and input -------------------------------------------------
  # In the browser GLFW comes from Emscripten's `contrib.glfw3` port (see
  # AfApplet.cmake); on desktop it is built from source.
  if(NOT EMSCRIPTEN AND NOT TARGET glfw)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(af_glfw
      URL https://github.com/glfw/glfw/archive/refs/tags/${AF_GLFW_VERSION}.tar.gz
      DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
    FetchContent_MakeAvailable(af_glfw)
  endif()

  # --- Dear ImGui: immediate-mode GUI ------------------------------------------
  af_fetch_sources(af_imgui
    https://github.com/ocornut/imgui/archive/refs/tags/${AF_IMGUI_VERSION}.tar.gz)
endmacro()
