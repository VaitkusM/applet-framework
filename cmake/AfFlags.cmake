# AfFlags.cmake — compiler and linker settings shared by every target.
#
# `af_flags` is an INTERFACE target.  Linking to it (directly, or through
# af_geom / af) gives a target the same language level, exception model and
# SIMD settings as the framework.  Under Emscripten these MUST agree across all
# translation units and at link time, which is why they live in one place.

include_guard(GLOBAL)

add_library(af_flags INTERFACE)
target_compile_features(af_flags INTERFACE cxx_std_20)

if(EMSCRIPTEN)
  # Native WebAssembly exceptions: near-zero cost when nothing is thrown, and
  # required because some geometry libraries report errors by throwing.
  # SIMD128 lets Eigen vectorise its kernels (supported by all current browsers).
  target_compile_options(af_flags INTERFACE -fwasm-exceptions -msimd128)
  target_link_options(af_flags INTERFACE -fwasm-exceptions)
endif()

# Warnings for the framework's own sources (not propagated to dependents).
function(af_enable_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()
