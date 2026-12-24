// Thin RAII wrappers over the few OpenGL objects the framework needs.
//
// These are deliberately minimal: they own a GL name, free it on destruction,
// and are movable but not copyable.  All of them require a current GL context,
// i.e. they may be created from App::setup() onwards.
#pragma once

#include <af/gl.hh>

#include <Eigen/Core>

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace af {

using Vec2f = Eigen::Vector2f;
using Vec3f = Eigen::Vector3f;
using Vec4f = Eigen::Vector4f;
using Mat3f = Eigen::Matrix3f;
using Mat4f = Eigen::Matrix4f;

namespace detail {
// Owner of one GL object name; `Deleter` is a function taking the name.
template <void (*Deleter)(GLuint)>
class GlHandle {
public:
  GlHandle() = default;
  explicit GlHandle(GLuint id) : id_(id) {}
  GlHandle(GlHandle&& o) noexcept : id_(std::exchange(o.id_, 0)) {}
  GlHandle& operator=(GlHandle&& o) noexcept {
    if (this != &o) { reset(); id_ = std::exchange(o.id_, 0); }
    return *this;
  }
  ~GlHandle() { reset(); }
  GLuint id() const { return id_; }
  explicit operator bool() const { return id_ != 0; }
  void reset() { if (id_) Deleter(std::exchange(id_, 0)); }

private:
  GLuint id_ = 0;
};
inline void deleteBuffer(GLuint id) { glDeleteBuffers(1, &id); }
inline void deleteVertexArray(GLuint id) { glDeleteVertexArrays(1, &id); }
inline void deleteTexture(GLuint id) { glDeleteTextures(1, &id); }
inline void deleteProgram(GLuint id) { glDeleteProgram(id); }
}  // namespace detail

// A linked GLSL program.  Sources are written once in "GLSL ES 3.00 style"
// without a #version line; the matching preamble for WebGL2 or desktop GL is
// prepended automatically.  Compilation errors throw std::runtime_error with
// the driver's log.
class Shader {
public:
  Shader() = default;
  Shader(std::string_view vertexSource, std::string_view fragmentSource);

  void use() const { glUseProgram(program_.id()); }
  explicit operator bool() const { return bool(program_); }

  // Uniform setters; the program must be in use.  Unknown names are ignored,
  // so optional uniforms may be optimised away by the driver.
  void set(const char* name, int v) const { glUniform1i(location(name), v); }
  void set(const char* name, float v) const { glUniform1f(location(name), v); }
  void set(const char* name, const Vec2f& v) const { glUniform2fv(location(name), 1, v.data()); }
  void set(const char* name, const Vec3f& v) const { glUniform3fv(location(name), 1, v.data()); }
  void set(const char* name, const Vec4f& v) const { glUniform4fv(location(name), 1, v.data()); }
  void set(const char* name, const Mat3f& m) const { glUniformMatrix3fv(location(name), 1, GL_FALSE, m.data()); }
  void set(const char* name, const Mat4f& m) const { glUniformMatrix4fv(location(name), 1, GL_FALSE, m.data()); }

private:
  GLint location(const char* name) const;

  detail::GlHandle<detail::deleteProgram> program_;
  mutable std::unordered_map<std::string, GLint> locations_;  // cache: name -> location
};

// A vertex or index buffer.
class Buffer {
public:
  // Replace the buffer's contents.  `target` is GL_ARRAY_BUFFER or
  // GL_ELEMENT_ARRAY_BUFFER; for the latter a vertex array must be bound.
  template <class T>
  void set(GLenum target, std::span<const T> data, GLenum usage = GL_STATIC_DRAW) {
    if (!handle_) { GLuint id; glGenBuffers(1, &id); handle_ = Handle(id); }
    glBindBuffer(target, handle_.id());
    glBufferData(target, GLsizeiptr(data.size_bytes()), data.data(), usage);
  }
  GLuint id() const { return handle_.id(); }

private:
  using Handle = detail::GlHandle<detail::deleteBuffer>;
  Handle handle_;
};

// A vertex array object (the binding state of a set of buffers).
class VertexArray {
public:
  // Bind, creating the object on first use.
  void bind() {
    if (!handle_) { GLuint id; glGenVertexArrays(1, &id); handle_ = Handle(id); }
    glBindVertexArray(handle_.id());
  }
  GLuint id() const { return handle_.id(); }
  // Attach `buffer` as float attribute `index` with `components` per vertex.
  // `divisor` 1 makes it a per-instance attribute.  The array must be bound.
  static void attribute(GLuint index, const Buffer& buffer, int components, GLsizei stride = 0,
                        std::size_t offset = 0, GLuint divisor = 0) {
    glBindBuffer(GL_ARRAY_BUFFER, buffer.id());
    glEnableVertexAttribArray(index);
    glVertexAttribPointer(index, components, GL_FLOAT, GL_FALSE, stride,
                          reinterpret_cast<const void*>(offset));
    glVertexAttribDivisor(index, divisor);
  }

private:
  using Handle = detail::GlHandle<detail::deleteVertexArray>;
  Handle handle_;
};

// An RGBA8 2D texture with clamped edges.
class Texture {
public:
  // What is shown between the pixels: a blend of the nearest four, or the
  // nearest one (a picture whose pixels are to be seen as squares).
  enum class Filter { Linear, Nearest };

  Texture() = default;
  // `rgba` holds width*height*4 bytes, first row = t 0 (null: the contents
  // are left undefined, for update() to fill).
  Texture(int width, int height, const unsigned char* rgba, Filter filter = Filter::Linear);
  // Decode an image file held in memory (see decodeImage() in af/image.hh
  // for the formats).  Throws af::Error on failure.
  static Texture fromImage(std::span<const unsigned char> encoded, Filter filter = Filter::Linear);

  // Replace the pixels — the frames of a video, an image that is being
  // computed.  The storage is kept while the size stays the same.  On a
  // texture that has none yet (default-constructed) this creates it.  Leaves
  // the texture bound to the active texture unit.
  void update(int width, int height, const unsigned char* rgba);

  void bind(int unit) const {
    glActiveTexture(GL_TEXTURE0 + GLenum(unit));
    glBindTexture(GL_TEXTURE_2D, handle_.id());
  }
  explicit operator bool() const { return bool(handle_); }
  // The GL name, e.g. for ImGui::Image(ImTextureID(texture.id()), size); 0 if there is no texture.
  GLuint id() const { return handle_.id(); }
  // The size in pixels; 0 if there is no texture.
  int width() const { return width_; }
  int height() const { return height_; }

private:
  detail::GlHandle<detail::deleteTexture> handle_;
  int width_ = 0, height_ = 0;
  Filter filter_ = Filter::Linear;
};

}  // namespace af
