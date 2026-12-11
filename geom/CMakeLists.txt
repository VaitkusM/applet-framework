# af_geom — the numerical / geometry kernel: meshes, curvature, mesh file
# formats, NURBS evaluation and colour maps.  Depends on the C++ standard
# library and Eigen only, so it can be used (and tested) without any graphics.

add_library(af_geom STATIC
  src/color.cc
  src/curvature.cc
  src/isolines.cc
  src/mesh.cc
  src/mesh_io.cc
  src/pick.cc
  src/spline.cc
  src/text.cc)
target_include_directories(af_geom PUBLIC include)
target_link_libraries(af_geom PUBLIC af_flags Eigen3::Eigen)
af_enable_warnings(af_geom)

if(AF_BUILD_TESTS)
  add_executable(af_geom_tests
    tests/main.cc
    tests/test_color.cc
    tests/test_curvature.cc
    tests/test_isolines.cc
    tests/test_mesh.cc
    tests/test_mesh_io.cc
    tests/test_pick.cc
    tests/test_spline.cc)
  target_link_libraries(af_geom_tests PRIVATE af_geom doctest::doctest)
  af_enable_warnings(af_geom_tests)
  if(EMSCRIPTEN)
    # ctest runs the binary with node (CMAKE_CROSSCOMPILING_EMULATOR); the
    # curvature tests build meshes that outgrow the default heap and stack.
    target_link_options(af_geom_tests PRIVATE
      -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=4MB)
  endif()
  add_test(NAME af_geom COMMAND af_geom_tests)
endif()
