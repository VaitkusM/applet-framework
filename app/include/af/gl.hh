// OpenGL headers for both targets.
//
// The framework restricts itself to the intersection of WebGL2 (OpenGL ES 3.0)
// and desktop OpenGL 3.3 core, so the same rendering code runs in the browser
// and natively.  Include this header instead of any platform GL header.
#pragma once

#if defined(__EMSCRIPTEN__)
#  include <GLES3/gl3.h>
#else
#  include <glad/gl.h>
#endif
