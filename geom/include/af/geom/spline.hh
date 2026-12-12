// A small NURBS kernel for display: evaluation and tessellation of Bézier,
// B-spline and rational curves and tensor-product surfaces.
//
// Algorithm numbers (A2.3 etc.) refer to Piegl & Tiller, "The NURBS Book",
// 2nd edition. The structs are plain aggregates; the invariants stated on
// their members are preconditions of the member functions and are not checked.
#pragma once

#include "af/geom/mesh.hh"
#include "af/geom/types.hh"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace af {

/// B-spline basis functions N_0 .. N_{count-1} of one parameter direction.
struct BSplineBasis {
  int degree = 0;
  /// Non-decreasing, size = count() + degree + 1, with lo() < hi() and no
  /// value repeated more than degree + 1 times.
  std::vector<double> knots;

  /// Bernstein basis on [0, 1]: knots {0 x (degree+1), 1 x (degree+1)}.
  static BSplineBasis bezier(int degree);

  /// `count` (> degree) basis functions on [0, 1] with equally spaced interior
  /// knots and end knots of multiplicity degree + 1, so that a curve
  /// interpolates its first and last control point.
  static BSplineBasis clampedUniform(int degree, int count);

  /// Number of basis functions, i.e. of control points.
  int count() const { return static_cast<int>(knots.size()) - degree - 1; }

  /// Parameter domain [lo(), hi()] = [knots[degree], knots[count()]].
  double lo() const { return knots[degree]; }
  double hi() const { return knots[count()]; }

  /// Index s of the knot span containing u: knots[s] <= u < knots[s+1] with
  /// degree <= s < count(). `u` is clamped into the domain, and hi() belongs
  /// to the last non-empty span. O(log count).
  int findSpan(double u) const;

  /// The degree + 1 basis functions that can be non-zero at u (clamped into
  /// the domain), and their derivatives up to order `nd` (A2.3):
  ///
  ///   out(k, j) = k-th derivative of N_{span-degree+j},  k = 0..nd, j = 0..degree.
  ///
  /// `out` is resized to (nd+1) x (degree+1). Returns the span, so the first
  /// control point involved is `span - degree`. O(degree^2 + nd * degree).
  int eval(double u, int nd, Eigen::MatrixXd& out) const;
};

/// NURBS curve C(u) = sum_i N_i(u) w_i P_i / sum_i N_i(u) w_i.
struct NurbsCurve {
  BSplineBasis basis;
  std::vector<Vec3> points;     ///< control points, size = basis.count()
  std::vector<double> weights;  ///< positive, one per point; empty = non-rational (all 1)

  /// Point at parameter u (clamped into the domain).
  Vec3 eval(double u) const;

  /// Point and derivatives: der[k] = d^k C / du^k for k = 0..nd. `der` is
  /// resized to nd + 1. Rational curves use the quotient rule (A4.2).
  void eval(double u, int nd, std::vector<Vec3>& der) const;

  /// Polyline of `n` points at equally spaced parameters from lo() to hi()
  /// inclusive (n < 2 is treated as 2).
  std::vector<Vec3> sample(int n) const;
};

/// Tensor-product NURBS surface
/// S(u, v) = sum_ij N_i(u) M_j(v) w_ij P_ij / sum_ij N_i(u) M_j(v) w_ij.
struct NurbsSurface {
  BSplineBasis basisU, basisV;
  /// Control net in row-major order: index = i * basisV.count() + j, with i
  /// along u; size = basisU.count() * basisV.count().
  std::vector<Vec3> points;
  std::vector<double> weights;  ///< positive, one per point; empty = non-rational (all 1)

  /// Control point P_ij.
  const Vec3& point(int i, int j) const { return points[index(i, j)]; }
  Vec3& point(int i, int j) { return points[index(i, j)]; }

  /// Point at (u, v) (each clamped into its domain).
  Vec3 eval(double u, double v) const;

  /// Point and partial derivatives: der(k, l) = d^(k+l) S / du^k dv^l for
  /// k + l <= nd. `der` is resized to (nd+1) x (nd+1); the entries with
  /// k + l > nd are set to zero. Rational surfaces use the quotient rule (A4.4).
  void eval(double u, double v, int nd,
            Eigen::Matrix<Vec3, Eigen::Dynamic, Eigen::Dynamic>& der) const;

 private:
  std::size_t index(int i, int j) const {
    return static_cast<std::size_t>(i) * static_cast<std::size_t>(basisV.count()) +
           static_cast<std::size_t>(j);
  }
};

/// Triangle mesh of a surface on a resU x resV grid of vertices at equally
/// spaced parameters covering the whole domain (resolutions < 2 are treated
/// as 2). Vertex (i, j), with i along u, is stored at i * resV + j; each grid
/// cell gives the triangles [i,j], [i,j+1], [i+1,j] and [i+1,j], [i,j+1],
/// [i+1,j+1], whose normals point along dS/dv x dS/du.
///
/// Basis functions are evaluated once per grid row and column, and each row
/// is evaluated as an isoparametric curve: O(resU * resV * degreeV) plus
/// O(resU * degreeU * basisV.count()).
TriMesh tessellate(const NurbsSurface& surface, int resU, int resV);

/// Parses a Bézier surface in `.bzr` format: whitespace-separated text with
/// the degrees `n m` (in u and v, each from 1 to 64) followed by the
/// (n+1) * (m+1) control points `x y z` in the order of NurbsSurface::points.
/// Anything after the last control point is ignored. Throws af::Error on
/// malformed input, and for coordinates that are not finite numbers.
NurbsSurface readBZR(std::string_view data);

/// Inverse of readBZR(); coordinates read back exactly. Throws af::Error if
/// the surface is not a non-rational Bézier patch (one polynomial segment per
/// direction, empty `weights`) of degrees >= 1 with (n+1) * (m+1) points.
std::string writeBZR(const NurbsSurface& surface);

}  // namespace af
