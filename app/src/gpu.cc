#include <af/gpu.hh>

#include <stb_image.h>

#include <stdexcept>
#include <vector>

namespace af {
namespace {

// The framework's shaders are written against GLSL ES 3.00.  Desktop GL 3.3
// accepts the same code once the version line is swapped and the (ES-only)
// precision statements are dropped.
#if defined(__EMSCRIPTEN__)
constexpr std::string_view kPreamble = "#version 300 es\nprecision highp float;\nprecision highp int;\n";
#else
constexpr std::string_view kPreamble = "#version 330 core\n";
#endif

GLuint compile(GLenum type, std::string_view source) {
  const GLuint shader = glCreateShader(type);
  const char* parts[] = {kPreamble.data(), source.data()};
  const GLint lengths[] = {GLint(kPreamble.size()), GLint(source.size())};
  glShaderSource(shader, 2, parts, lengths);
  glCompileShader(shader);
  GLint ok = GL_FALSE;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    GLint length = 0;
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
    std::string log(std::size_t(length > 0 ? length : 1), '\0');
    glGetShaderInfoLog(shader, length, nullptr, log.data());
    glDeleteShader(shader);
    throw std::runtime_error(std::string(type == GL_VERTEX_SHADER ? "vertex" : "fragment") +
                             " shader failed to compile:\n" + log);
  }
  return shader;
}

}  // namespace

Shader::Shader(std::string_view vertexSource, std::string_view fragmentSource) {
  const GLuint vs = compile(GL_VERTEX_SHADER, vertexSource);
  const GLuint fs = compile(GL_FRAGMENT_SHADER, fragmentSource);
  const GLuint program = glCreateProgram();
  glAttachShader(program, vs);
  glAttachShader(program, fs);
  glLinkProgram(program);
  glDeleteShader(vs);  // flagged for deletion; freed together with the program
  glDeleteShader(fs);
  GLint ok = GL_FALSE;
  glGetProgramiv(program, GL_LINK_STATUS, &ok);
  if (!ok) {
    GLint length = 0;
    glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
    std::string log(std::size_t(length > 0 ? length : 1), '\0');
    glGetProgramInfoLog(program, length, nullptr, log.data());
    glDeleteProgram(program);
    throw std::runtime_error("shader program failed to link:\n" + log);
  }
  program_ = detail::GlHandle<detail::deleteProgram>(program);
}

GLint Shader::location(const char* name) const {
  auto it = locations_.find(name);
  if (it == locations_.end())
    it = locations_.emplace(name, glGetUniformLocation(program_.id(), name)).first;
  return it->second;
}

Texture::Texture(int width, int height, const unsigned char* rgba) {
  GLuint id;
  glGenTextures(1, &id);
  handle_ = detail::GlHandle<detail::deleteTexture>(id);
  glBindTexture(GL_TEXTURE_2D, id);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
}

Texture Texture::fromImage(std::span<const unsigned char> encoded) {
  int width = 0, height = 0, channels = 0;
  unsigned char* pixels =
      stbi_load_from_memory(encoded.data(), int(encoded.size()), &width, &height, &channels, 4);
  if (!pixels) throw std::runtime_error(std::string("cannot decode image: ") + stbi_failure_reason());
  Texture texture(width, height, pixels);
  stbi_image_free(pixels);
  return texture;
}

}  // namespace af
