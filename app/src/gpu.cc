#include <af/gpu.hh>

#include <af/image.hh>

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

Texture::Texture(int width, int height, const unsigned char* rgba, Filter filter) : filter_(filter) {
  update(width, height, rgba);
}

void Texture::update(int width, int height, const unsigned char* rgba) {
  if (!handle_) {
    GLuint id;
    glGenTextures(1, &id);
    handle_ = detail::GlHandle<detail::deleteTexture>(id);
    glBindTexture(GL_TEXTURE_2D, id);
    const GLint filter = filter_ == Filter::Nearest ? GL_NEAREST : GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    width_ = height_ = 0;  // no storage yet (whatever a texture moved from here had)
  }
  glBindTexture(GL_TEXTURE_2D, handle_.id());
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  if (width == width_ && height == height_) {
    if (rgba) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  } else {
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    width_ = width;
    height_ = height;
  }
}

Texture Texture::fromImage(std::span<const unsigned char> encoded, Filter filter) {
  const Image image = decodeImage({reinterpret_cast<const char*>(encoded.data()), encoded.size()});
  return Texture(image.width, image.height, image.rgba.data(), filter);
}

}  // namespace af
