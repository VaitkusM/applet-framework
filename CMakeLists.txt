# applet-framework — a minimal framework for browser-based geometry applets.
#
# Targets
#   af_geom   numerical / geometry kernel (Eigen only, no graphics)
#   af        application layer: window, Dear ImGui, renderer, scene, scripting
#
# Use it from an applet repository with
#   add_subdirectory(extern/applet-framework)
#   af_add_applet(my-applet SOURCES src/main.cc)
# See docs/creating-an-applet.md.

cmake_minimum_required(VERSION 3.24)
project(applet-framework VERSION 0.1.0 LANGUAGES C CXX)

set(AF_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" CACHE INTERNAL "applet-framework source directory")
list(APPEND CMAKE_MODULE_PATH "${AF_ROOT}/cmake")
# Make the helper modules visible to the consuming project as well.
if(NOT PROJECT_IS_TOP_LEVEL)
  set(CMAKE_MODULE_PATH "${CMAKE_MODULE_PATH}" PARENT_SCOPE)
endif()

option(AF_BUILD_TESTS    "Build the framework's unit tests"    ${PROJECT_IS_TOP_LEVEL})
option(AF_BUILD_EXAMPLES "Build the framework's example applets" ${PROJECT_IS_TOP_LEVEL})
option(AF_BUILD_GUI      "Build the GUI library `af` (off: numerical kernel only)" ON)
option(AF_FETCH_DOCTEST  "Provide doctest::doctest even if the framework's tests are off" OFF)

include(AfFlags)
include(AfDeps)

if(AF_BUILD_TESTS)
  enable_testing()
endif()

add_subdirectory(geom)

if(AF_BUILD_GUI)
  include(AfApplet)
  add_subdirectory(app)
  if(AF_BUILD_EXAMPLES)
    add_subdirectory(examples/hello)
    add_subdirectory(examples/media)
  endif()
endif()
