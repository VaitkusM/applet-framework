# AfFlags.cmake — compiler and linker settings shared by every target.
#
#   af_abi_flags   settings that MUST agree across all translation units and
#                  at link time (under Emscripten: the exception model and
#                  SIMD).  Give it to third-party libraries that keep their
#                  own language level.
#   af_flags       af_abi_flags plus the framework's language level (C++20).
#                  Linking af_geom or af brings it along.

include_guard(GLOBAL)

add_library(af_abi_flags INTERFACE)
if(EMSCRIPTEN)
  # Native WebAssembly exceptions: near-zero cost when nothing is thrown, and
  # required because some geometry libraries report errors by throwing.
  # SIMD128 lets Eigen vectorise its kernels (supported by all current browsers).
  target_compile_options(af_abi_flags INTERFACE -fwasm-exceptions -msimd128)
  target_link_options(af_abi_flags INTERFACE -fwasm-exceptions)
endif()

add_library(af_flags INTERFACE)
target_link_libraries(af_flags INTERFACE af_abi_flags)
target_compile_features(af_flags INTERFACE cxx_std_20)
if(MSVC)
  # The sources are UTF-8, and so are the texts in them (translations): the
  # compiler is told, or it would take them for the system's code page.
  target_compile_options(af_flags INTERFACE /utf-8)
endif()

# Warnings for the framework's own sources (not propagated to dependents).
function(af_enable_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()
