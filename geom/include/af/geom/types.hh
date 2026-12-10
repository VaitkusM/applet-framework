// Basic vocabulary types shared by the whole framework.
#pragma once

#include <Eigen/Core>
#include <Eigen/Geometry>  // cross products on Vec3

#include <cstdint>
#include <limits>
#include <stdexcept>

namespace af {

using Vec2 = Eigen::Vector2d;
using Vec3 = Eigen::Vector3d;
using Vec4 = Eigen::Vector4d;

/// Vertex index. 32 bits, so that index lists can be handed to the GPU as they are.
using Index = std::uint32_t;

/// Thrown for invalid input data (parsers, format conversions); what() is a
/// message that can be shown to the user.
struct Error : std::runtime_error {
  using std::runtime_error::runtime_error;
};

/// Axis-aligned bounding box. A default-constructed box is empty; it becomes
/// non-empty with the first extend().
struct Box3 {
  Vec3 min = Vec3::Constant(std::numeric_limits<double>::infinity());
  Vec3 max = Vec3::Constant(-std::numeric_limits<double>::infinity());

  /// True if the box contains no point at all (a single point is not empty).
  bool empty() const { return (min.array() > max.array()).any(); }

  /// Grows the box to contain `p`.
  void extend(const Vec3& p) {
    min = min.cwiseMin(p);
    max = max.cwiseMax(p);
  }

  /// Grows the box to contain `box`; an empty `box` changes nothing.
  void extend(const Box3& box) {
    min = min.cwiseMin(box.min);
    max = max.cwiseMax(box.max);
  }

  /// Midpoint; the origin for an empty box.
  Vec3 center() const { return empty() ? Vec3(Vec3::Zero()) : Vec3(0.5 * (min + max)); }

  /// Edge lengths; zero for an empty box.
  Vec3 size() const { return empty() ? Vec3(Vec3::Zero()) : Vec3(max - min); }

  /// Length of the space diagonal; 0 for an empty box.
  double diagonal() const { return size().norm(); }
};

/// Closed interval [min, max] of scalar values, e.g. of a colour scale.
struct Range {
  double min = 0;
  double max = 0;
};

}  // namespace af
