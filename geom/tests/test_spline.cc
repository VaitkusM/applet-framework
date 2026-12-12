#include "af/geom/spline.hh"

#include <doctest.h>

#include <cmath>
#include <numbers>

using namespace af;

namespace {

using Derivatives = Eigen::Matrix<Vec3, Eigen::Dynamic, Eigen::Dynamic>;

bool near(const Vec3& a, const Vec3& b, double tolerance = 1e-12) { return (a - b).norm() <= tolerance; }

/// Bernstein polynomial B_{i,n}(t).
double bernstein(int n, int i, double t) {
  double binomial = 1;
  for (int k = 1; k <= i; ++k) binomial = binomial * (n - i + k) / k;
  return binomial * std::pow(t, i) * std::pow(1 - t, n - i);
}

/// Quarter of the unit circle from (1, 0, 0) to (0, 1, 0) as a rational quadratic.
NurbsCurve quarterCircle() {
  return {BSplineBasis::bezier(2), {{1, 0, 0}, {1, 1, 0}, {0, 1, 0}}, {1, std::numbers::sqrt2 / 2, 1}};
}

/// A cubic B-spline curve with 7 control points, optionally with weights.
NurbsCurve wigglyCurve(bool rational) {
  NurbsCurve curve{BSplineBasis::clampedUniform(3, 7),
                   {{0, 0, 0}, {1, 2, 0}, {2, -1, 1}, {3, 0, 2}, {4, 3, -1}, {5, 1, 0}, {6, 0, 1}},
                   {}};
  if (rational) curve.weights = {1, 0.5, 2, 1, 3, 0.8, 1};
  return curve;
}

/// A bicubic x biquadratic B-spline surface with several spans, optionally rational.
NurbsSurface wavySurface(bool rational) {
  NurbsSurface surface;
  surface.basisU = BSplineBasis::clampedUniform(3, 6);
  surface.basisV = BSplineBasis::clampedUniform(2, 5);
  for (int i = 0; i < 6; ++i) {
    for (int j = 0; j < 5; ++j) {
      surface.points.emplace_back(i, j, std::sin(1.3 * i) * std::cos(0.9 * j) + 0.1 * i * j);
      if (rational) surface.weights.push_back(1 + 0.5 * std::sin(i + 2.0 * j));
    }
  }
  return surface;
}

/// A Bézier patch of degree 3 x 2 with arbitrary control points.
NurbsSurface bezierPatch() {
  NurbsSurface surface;
  surface.basisU = BSplineBasis::bezier(3);
  surface.basisV = BSplineBasis::bezier(2);
  for (int i = 0; i <= 3; ++i) {
    for (int j = 0; j <= 2; ++j) surface.points.emplace_back(i, j + 0.1 * i * i, std::cos(i + 2.0 * j));
  }
  return surface;
}

}  // namespace

// --- BSplineBasis ------------------------------------------------------------

TEST_CASE("BSplineBasis constructors") {
  const BSplineBasis bezier = BSplineBasis::bezier(3);
  CHECK(bezier.degree == 3);
  CHECK(bezier.knots == std::vector<double>{0, 0, 0, 0, 1, 1, 1, 1});
  CHECK(bezier.count() == 4);
  CHECK(bezier.lo() == 0);
  CHECK(bezier.hi() == 1);

  const BSplineBasis uniform = BSplineBasis::clampedUniform(2, 5);
  CHECK(uniform.degree == 2);
  REQUIRE(uniform.knots.size() == 8);
  const double expected[] = {0, 0, 0, 1.0 / 3, 2.0 / 3, 1, 1, 1};
  for (std::size_t i = 0; i < 8; ++i) CHECK(uniform.knots[i] == doctest::Approx(expected[i]));
  CHECK(uniform.count() == 5);
  CHECK(uniform.lo() == 0);
  CHECK(uniform.hi() == 1);
}

TEST_CASE("BSplineBasis::findSpan") {
  const BSplineBasis basis{2, {0, 0, 0, 1, 2, 2, 3, 3, 3}};  // double knot at 2
  REQUIRE(basis.count() == 6);
  CHECK(basis.findSpan(0) == 2);
  CHECK(basis.findSpan(0.5) == 2);
  CHECK(basis.findSpan(1) == 3);
  CHECK(basis.findSpan(1.5) == 3);
  CHECK(basis.findSpan(2) == 5);  // the empty span 4 is skipped
  CHECK(basis.findSpan(2.5) == 5);
  CHECK(basis.findSpan(3) == 5);  // the end belongs to the last span
  CHECK(basis.findSpan(-1) == 2);  // clamped
  CHECK(basis.findSpan(7) == 5);

  // Not clamped: the domain is [knots[2], knots[4]] = [2, 4].
  const BSplineBasis open{2, {0, 1, 2, 3, 4, 5, 6}};
  CHECK(open.lo() == 2);
  CHECK(open.hi() == 4);
  CHECK(open.findSpan(2) == 2);
  CHECK(open.findSpan(3.5) == 3);
  CHECK(open.findSpan(4) == 3);
}

TEST_CASE("BSplineBasis::eval: partition of unity, derivatives sum to zero") {
  const BSplineBasis bases[] = {BSplineBasis::bezier(1), BSplineBasis::bezier(5), BSplineBasis::clampedUniform(3, 9),
                                BSplineBasis{2, {0, 0, 0, 1, 2, 2, 3, 3, 3}}, BSplineBasis{3, {0, 1, 2, 3, 4, 5, 6, 7, 8}}};
  Eigen::MatrixXd N;
  for (const BSplineBasis& basis : bases) {
    const int nd = basis.degree + 2;  // beyond the degree: zero
    for (int s = 0; s <= 20; ++s) {
      const double u = basis.lo() + (basis.hi() - basis.lo()) * s / 20;
      const int span = basis.eval(u, nd, N);
      CAPTURE(basis.degree);
      CAPTURE(u);
      CHECK(span == basis.findSpan(u));
      REQUIRE(N.rows() == nd + 1);
      REQUIRE(N.cols() == basis.degree + 1);
      CHECK(N.row(0).sum() == doctest::Approx(1));
      CHECK(N.row(0).minCoeff() >= 0);
      for (int k = 1; k <= nd; ++k) CHECK(std::abs(N.row(k).sum()) < 1e-9);
      for (int k = basis.degree + 1; k <= nd; ++k) CHECK(N.row(k).isZero(0));
    }
  }
}

TEST_CASE("BSplineBasis::eval of a Bézier basis gives the Bernstein polynomials") {
  const int p = 4;
  const BSplineBasis basis = BSplineBasis::bezier(p);
  Eigen::MatrixXd N;
  for (const double t : {0.0, 0.2, 0.5, 0.9, 1.0}) {
    basis.eval(t, 1, N);
    for (int i = 0; i <= p; ++i) {
      CHECK(N(0, i) == doctest::Approx(bernstein(p, i, t)));
      // B'_{i,p} = p (B_{i-1,p-1} - B_{i,p-1})
      const double derivative = p * ((i > 0 ? bernstein(p - 1, i - 1, t) : 0) - (i < p ? bernstein(p - 1, i, t) : 0));
      CHECK(N(1, i) == doctest::Approx(derivative));
    }
  }
}

TEST_CASE("BSplineBasis::eval derivatives match finite differences") {
  const BSplineBasis basis = BSplineBasis::clampedUniform(3, 8);
  const double h = 1e-5;
  Eigen::MatrixXd N, lower, upper;
  for (const double u : {0.07, 0.33, 0.5, 0.71, 0.94}) {  // away from knots, where spans change
    const int span = basis.eval(u, 3, N);
    REQUIRE(basis.eval(u - h, 2, lower) == span);
    REQUIRE(basis.eval(u + h, 2, upper) == span);
    for (int k = 1; k <= 3; ++k) {
      for (int j = 0; j <= 3; ++j) {
        const double difference = (upper(k - 1, j) - lower(k - 1, j)) / (2 * h);
        CHECK(N(k, j) == doctest::Approx(difference).epsilon(1e-6).scale(100));
      }
    }
  }
}

// --- NurbsCurve --------------------------------------------------------------

TEST_CASE("NurbsCurve: a Bézier curve against direct Bernstein evaluation") {
  const NurbsCurve curve{BSplineBasis::bezier(3), {{0, 0, 0}, {1, 2, 0}, {3, 2, 1}, {4, 0, 0}}, {}};
  for (const double t : {0.0, 0.1, 0.5, 0.8, 1.0}) {
    Vec3 expected = Vec3::Zero();
    for (int i = 0; i <= 3; ++i) expected += bernstein(3, i, t) * curve.points[static_cast<std::size_t>(i)];
    CHECK(near(curve.eval(t), expected));
  }
  CHECK(curve.eval(0) == curve.points.front());
  CHECK(curve.eval(1) == curve.points.back());
  CHECK(curve.eval(-5) == curve.points.front());  // clamped into the domain
  CHECK(curve.eval(5) == curve.points.back());
}

TEST_CASE("NurbsCurve: a rational quadratic quarter circle") {
  const NurbsCurve circle = quarterCircle();
  std::vector<Vec3> der;
  for (int s = 0; s <= 16; ++s) {
    const double u = s / 16.0;
    const Vec3 p = circle.eval(u);
    CHECK(p.norm() == doctest::Approx(1).epsilon(1e-14));
    CHECK(p.z() == 0);

    circle.eval(u, 2, der);
    REQUIRE(der.size() == 3);
    CHECK(near(der[0], p));
    CHECK(std::abs(der[1].dot(p)) < 1e-13);  // the velocity is tangent
    CHECK(der[1].norm() > 0.5);
    // For |C| = 1: C.C'' = -|C'|^2.
    CHECK(der[2].dot(p) == doctest::Approx(-der[1].squaredNorm()));
  }
  CHECK(near(circle.eval(0.5), Vec3(1, 1, 0).normalized()));
}

TEST_CASE("NurbsCurve: derivatives match central finite differences") {
  for (const bool rational : {false, true}) {
    const NurbsCurve curve = wigglyCurve(rational);
    const double h = 1e-5;
    std::vector<Vec3> der, lower, upper;
    for (const double u : {0.05, 0.3, 0.45, 0.62, 0.9}) {
      CAPTURE(rational);
      CAPTURE(u);
      curve.eval(u, 3, der);
      curve.eval(u - h, 2, lower);
      curve.eval(u + h, 2, upper);
      REQUIRE(der.size() == 4);
      CHECK(near(der[0], curve.eval(u)));
      for (std::size_t k = 1; k <= 3; ++k) {
        const Vec3 difference = (upper[k - 1] - lower[k - 1]) / (2 * h);
        CHECK(near(der[k], difference, 1e-6 * (1 + der[k].norm())));
      }
    }
  }
}

TEST_CASE("NurbsCurve: unit weights change nothing") {
  NurbsCurve curve = wigglyCurve(false);
  const Vec3 polynomial = curve.eval(0.37);
  curve.weights.assign(curve.points.size(), 4.0);  // a common factor cancels
  CHECK(near(curve.eval(0.37), polynomial, 1e-14));
}

TEST_CASE("NurbsCurve::sample") {
  const NurbsCurve curve = wigglyCurve(true);
  const auto polyline = curve.sample(11);
  REQUIRE(polyline.size() == 11);
  CHECK(polyline.front() == curve.points.front());
  CHECK(polyline.back() == curve.points.back());
  for (int i = 0; i <= 10; ++i) CHECK(near(polyline[static_cast<std::size_t>(i)], curve.eval(i / 10.0)));
  CHECK(curve.sample(0).size() == 2);
}

// --- NurbsSurface ------------------------------------------------------------

TEST_CASE("NurbsSurface: bilinear patch") {
  NurbsSurface patch{BSplineBasis::bezier(1), BSplineBasis::bezier(1), {{0, 0, 0}, {0, 1, 0}, {1, 0, 0}, {1, 1, 1}}, {}};
  CHECK(patch.point(1, 0) == Vec3(1, 0, 0));  // i along u
  CHECK(patch.point(0, 1) == Vec3(0, 1, 0));
  for (const double u : {0.0, 0.25, 1.0}) {
    for (const double v : {0.0, 0.6, 1.0}) CHECK(near(patch.eval(u, v), Vec3(u, v, u * v)));
  }

  Derivatives der;
  patch.eval(0.25, 0.6, 2, der);
  REQUIRE(der.rows() == 3);
  REQUIRE(der.cols() == 3);
  CHECK(near(der(0, 0), Vec3(0.25, 0.6, 0.15)));
  CHECK(near(der(1, 0), Vec3(1, 0, 0.6)));
  CHECK(near(der(0, 1), Vec3(0, 1, 0.25)));
  CHECK(near(der(1, 1), Vec3(0, 0, 1)));
  CHECK(near(der(2, 0), Vec3::Zero()));
  CHECK(near(der(0, 2), Vec3::Zero()));
  CHECK(der(2, 2) == Vec3::Zero());  // order above nd: zero by convention

  patch.point(1, 1) = Vec3(1, 1, 5);
  CHECK(near(patch.eval(1, 1), Vec3(1, 1, 5)));
}

TEST_CASE("NurbsSurface: a Bézier patch against direct Bernstein evaluation") {
  const NurbsSurface patch = bezierPatch();
  for (const double u : {0.0, 0.3, 0.5, 1.0}) {
    for (const double v : {0.0, 0.45, 1.0}) {
      Vec3 expected = Vec3::Zero();
      for (int i = 0; i <= 3; ++i) {
        for (int j = 0; j <= 2; ++j) expected += bernstein(3, i, u) * bernstein(2, j, v) * patch.point(i, j);
      }
      CHECK(near(patch.eval(u, v), expected));
    }
  }
  // The corners of the control net are interpolated.
  CHECK(patch.eval(0, 0) == patch.point(0, 0));
  CHECK(patch.eval(1, 0) == patch.point(3, 0));
  CHECK(patch.eval(0, 1) == patch.point(0, 2));
  CHECK(patch.eval(1, 1) == patch.point(3, 2));
}

TEST_CASE("NurbsSurface: derivatives match central finite differences") {
  for (const bool rational : {false, true}) {
    const NurbsSurface surface = wavySurface(rational);
    const double h = 1e-5;
    Derivatives der, lower, upper;
    for (const double u : {0.1, 0.4, 0.85}) {
      for (const double v : {0.2, 0.5, 0.9}) {
        CAPTURE(rational);
        CAPTURE(u);
        CAPTURE(v);
        surface.eval(u, v, 3, der);
        CHECK(near(der(0, 0), surface.eval(u, v)));
        // Each derivative of order k + l is the difference quotient, in u or
        // in v, of a derivative of order k + l - 1.
        surface.eval(u - h, v, 2, lower);
        surface.eval(u + h, v, 2, upper);
        for (int k = 1; k <= 3; ++k) {
          for (int l = 0; k + l <= 3; ++l) {
            const Vec3 difference = (upper(k - 1, l) - lower(k - 1, l)) / (2 * h);
            CHECK(near(der(k, l), difference, 1e-6 * (1 + der(k, l).norm())));
          }
        }
        surface.eval(u, v - h, 2, lower);
        surface.eval(u, v + h, 2, upper);
        for (int l = 1; l <= 3; ++l) {
          for (int k = 0; k + l <= 3; ++k) {
            const Vec3 difference = (upper(k, l - 1) - lower(k, l - 1)) / (2 * h);
            CHECK(near(der(k, l), difference, 1e-6 * (1 + der(k, l).norm())));
          }
        }
      }
    }
  }
}

TEST_CASE("NurbsSurface: a rational patch reproduces a cylinder") {
  // Quarter circle in u (see quarterCircle()), extruded along z in v.
  const double w = std::numbers::sqrt2 / 2;
  const NurbsSurface cylinder{BSplineBasis::bezier(2), BSplineBasis::bezier(1),
                              {{1, 0, 0}, {1, 0, 2}, {1, 1, 0}, {1, 1, 2}, {0, 1, 0}, {0, 1, 2}},
                              {1, 1, w, w, 1, 1}};
  Derivatives der;
  for (const double u : {0.0, 0.2, 0.5, 0.77, 1.0}) {
    for (const double v : {0.0, 0.3, 1.0}) {
      const Vec3 p = cylinder.eval(u, v);
      CHECK(std::hypot(p.x(), p.y()) == doctest::Approx(1).epsilon(1e-14));
      CHECK(p.z() == doctest::Approx(2 * v));

      cylinder.eval(u, v, 1, der);
      CHECK(near(der(0, 0), p));
      CHECK(near(der(0, 1), Vec3(0, 0, 2)));
      const Vec3 normal = der(1, 0).cross(der(0, 1)).normalized();
      CHECK(near(normal, Vec3(p.x(), p.y(), 0), 1e-12));  // radial
    }
  }
}

// --- tessellate --------------------------------------------------------------

TEST_CASE("tessellate: layout of vertices and triangles") {
  for (const bool rational : {false, true}) {
    const NurbsSurface surface = wavySurface(rational);
    const int resU = 7, resV = 4;
    const TriMesh mesh = tessellate(surface, resU, resV);

    REQUIRE(mesh.points.size() == 28);
    for (int i = 0; i < resU; ++i) {
      for (int j = 0; j < resV; ++j) {
        const Vec3 expected = surface.eval(i / 6.0, j / 3.0);
        CHECK(near(mesh.points[static_cast<std::size_t>(i * resV + j)], expected));
      }
    }
    CHECK(mesh.points.front() == surface.point(0, 0));
    CHECK(mesh.points.back() == surface.point(5, 4));

    REQUIRE(mesh.triangles.size() == 36);
    CHECK(mesh.triangles[0] == std::array<Index, 3>{0, 1, 4});
    CHECK(mesh.triangles[1] == std::array<Index, 3>{4, 1, 5});
    CHECK(mesh.triangles[2] == std::array<Index, 3>{1, 2, 5});
    CHECK(mesh.triangles.back() == std::array<Index, 3>{26, 23, 27});
  }
}

TEST_CASE("tessellate: parameter domains other than [0, 1], minimal resolution") {
  NurbsSurface surface = wavySurface(false);
  for (double& knot : surface.basisU.knots) knot = 2 + 3 * knot;  // [2, 5]
  const TriMesh mesh = tessellate(surface, 3, 2);
  REQUIRE(mesh.points.size() == 6);
  CHECK(near(mesh.points[2], surface.eval(3.5, 0)));
  CHECK(near(mesh.points[5], surface.eval(5, 1)));

  // Triangles face along dS/dv x dS/du.
  Derivatives der;
  surface.eval(2, 0, 1, der);
  const auto& t = mesh.triangles.front();
  const Vec3 normal = (mesh.points[t[1]] - mesh.points[t[0]]).cross(mesh.points[t[2]] - mesh.points[t[0]]);
  CHECK(normal.dot(der(0, 1).cross(der(1, 0))) > 0);

  CHECK(tessellate(surface, 0, 1).points.size() == 4);  // at least 2 x 2
  CHECK(tessellate(surface, 0, 1).triangles.size() == 2);
}

// --- .bzr --------------------------------------------------------------------

TEST_CASE("readBZR") {
  const NurbsSurface surface = readBZR(
      "2 1\n"
      "0 0 0   0 1 0\n"
      "1 0 1   1 1 1\r\n"
      "2 0 0   2 1 0.5\n"
      "this trailing content is ignored\n");
  CHECK(surface.basisU.degree == 2);
  CHECK(surface.basisV.degree == 1);
  CHECK(surface.basisU.knots == BSplineBasis::bezier(2).knots);
  CHECK(surface.basisV.knots == BSplineBasis::bezier(1).knots);
  CHECK(surface.weights.empty());
  REQUIRE(surface.points.size() == 6);
  CHECK(surface.point(0, 1) == Vec3(0, 1, 0));
  CHECK(surface.point(1, 0) == Vec3(1, 0, 1));
  CHECK(surface.point(2, 1) == Vec3(2, 1, 0.5));
  CHECK(near(surface.eval(0.5, 0), Vec3(1, 0, 0.5)));
}

TEST_CASE("BZR round trip is exact") {
  NurbsSurface surface = bezierPatch();
  surface.point(1, 1) = Vec3(1.0 / 3.0, -1e-20, 6.02214076e23);
  const NurbsSurface copy = readBZR(writeBZR(surface));
  CHECK(copy.basisU.degree == 3);
  CHECK(copy.basisV.degree == 2);
  CHECK(copy.points == surface.points);
  CHECK(writeBZR(readBZR("1 1 0 0 0 0 1 0 1 0 0 1 1 0.5")) == "1 1\n0 0 0\n0 1 0\n1 0 0\n1 1 0.5\n");
}

TEST_CASE("BZR: malformed input") {
  CHECK_THROWS_AS(readBZR(""), Error);
  CHECK_THROWS_AS(readBZR("3"), Error);
  CHECK_THROWS_AS(readBZR("a b"), Error);
  CHECK_THROWS_AS(readBZR("0 1 0 0 0 1 1 1"), Error);                 // degree 0
  CHECK_THROWS_AS(readBZR("-1 1 0 0 0 1 1 1"), Error);
  CHECK_THROWS_AS(readBZR("1 1 0 0 0 0 1 0 1 0 0 1 1"), Error);       // a coordinate short
  CHECK_THROWS_AS(readBZR("1 1 0 0 0 0 1 0 1 0 0 1 1 x"), Error);
  CHECK_THROWS_AS(readBZR("2000000000 2000000000 0 0 0"), Error);     // absurd degrees
  // A degree whose evaluation would need gigabytes, with all its points present.
  {
    std::string huge = "20000 1";
    for (int i = 0; i < 2 * 20001; ++i) huge += " 0 0 0";
    CHECK_THROWS_AS(readBZR(huge), Error);
    // The highest degree taken, and the first that is not.
    const auto flat = [](int degree) {
      std::string text = std::to_string(degree) + " 1";
      for (int i = 0; i < 2 * (degree + 1); ++i) text += " 0 0 0";
      return text;
    };
    CHECK_NOTHROW(readBZR(flat(64)));
    CHECK_THROWS_AS(readBZR(flat(65)), Error);
  }
  CHECK_THROWS_AS(readBZR("1 1 0 0 0 0 1 0 1 0 0 1 1 1e999"), Error);  // overflows to infinity
  CHECK_NOTHROW(readBZR("1 1 0 0 0 0 1 0 1 0 0 1 1 0"));
}

TEST_CASE("writeBZR writes only what readBZR reads") {
  NurbsSurface constant;  // degree 0 in u
  constant.basisU = BSplineBasis::bezier(0);
  constant.basisV = BSplineBasis::bezier(1);
  constant.points = {Vec3(0, 0, 0), Vec3(0, 1, 0)};
  CHECK_THROWS_AS(writeBZR(constant), Error);
  NurbsSurface short_ = bezierPatch();
  short_.points.pop_back();
  CHECK_THROWS_AS(writeBZR(short_), Error);
  CHECK_NOTHROW(readBZR(writeBZR(bezierPatch())));
}

TEST_CASE("writeBZR accepts Bézier surfaces only") {
  CHECK_THROWS_AS(writeBZR(wavySurface(false)), Error);  // several spans
  NurbsSurface rational = bezierPatch();
  rational.weights.assign(rational.points.size(), 1.0);
  CHECK_THROWS_AS(writeBZR(rational), Error);
  NurbsSurface unclamped = bezierPatch();
  unclamped.basisV.knots = {0, 1, 2, 3, 4, 5};  // one span, but not Bernstein
  CHECK_THROWS_AS(writeBZR(unclamped), Error);
}
