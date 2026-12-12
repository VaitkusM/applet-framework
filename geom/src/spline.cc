#include "af/geom/spline.hh"

#include "text.hh"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace af {
namespace {

/// Homogeneous form (w * p, w) of a weighted control point. Sums of these
/// with basis function coefficients are projected back by unlifted().
Vec4 lifted(const Vec3& p, double w) { return {w * p.x(), w * p.y(), w * p.z(), w}; }

/// Point of a homogeneous sum. Non-rational sums have w = 1 up to rounding;
/// not dividing by it keeps polynomial evaluation exact to the last bit.
Vec3 unlifted(const Vec4& h, bool rational) {
  return rational ? Vec3(h.head<3>() / h.w()) : Vec3(h.head<3>());
}

/// Parameter of sample i of n (>= 2), equally spaced over the domain and
/// exact at both ends.
double sampleParameter(const BSplineBasis& basis, int i, int n) {
  return std::lerp(basis.lo(), basis.hi(), static_cast<double>(i) / (n - 1));
}

/// Binomial coefficient "n choose k" for the small orders of derivatives.
double binomial(int n, int k) {
  double result = 1;
  for (int i = 1; i <= k; ++i) result = result * (n - k + i) / i;
  return result;
}

/// Point of `curve` at u, with the caller's scratch matrix for the basis.
Vec3 curvePoint(const NurbsCurve& curve, double u, Eigen::MatrixXd& N) {
  const int first = curve.basis.eval(u, 0, N) - curve.basis.degree;
  const bool rational = !curve.weights.empty();
  Vec4 sum = Vec4::Zero();
  for (int j = 0; j <= curve.basis.degree; ++j) {
    const auto i = static_cast<std::size_t>(first + j);
    sum += N(0, j) * lifted(curve.points[i], rational ? curve.weights[i] : 1.0);
  }
  return unlifted(sum, rational);
}

}  // namespace

// --- BSplineBasis ------------------------------------------------------------

BSplineBasis BSplineBasis::bezier(int degree) { return clampedUniform(degree, degree + 1); }

BSplineBasis BSplineBasis::clampedUniform(int degree, int count) {
  BSplineBasis basis;
  basis.degree = degree;
  basis.knots.reserve(static_cast<std::size_t>(count + degree + 1));
  // `degree` extra knots at each end of the equally spaced span boundaries.
  const int spans = count - degree;
  basis.knots.assign(static_cast<std::size_t>(degree), 0.0);
  for (int i = 0; i <= spans; ++i) basis.knots.push_back(static_cast<double>(i) / spans);
  basis.knots.insert(basis.knots.end(), static_cast<std::size_t>(degree), 1.0);
  return basis;
}

int BSplineBasis::findSpan(double u) const {
  // The knots bounding the domain, knots[degree] .. knots[count()].
  const auto first = knots.begin() + degree;
  const auto last = knots.begin() + count() + 1;
  // Inside the domain the span starts at the last knot <= u. At hi() (and
  // beyond) that span would be empty: take the last knot < hi() instead.
  const auto next = u < hi() ? std::upper_bound(first, last, std::max(u, lo()))
                             : std::lower_bound(first, last, hi());
  return static_cast<int>(next - knots.begin()) - 1;
}

int BSplineBasis::eval(double u, int nd, Eigen::MatrixXd& out) const {
  const int p = degree;
  const int span = findSpan(u);
  u = std::clamp(u, lo(), hi());

  // Triangular scheme of the Cox-de Boor recursion. Above and on the diagonal,
  // ndu(r, j) is the r-th non-zero basis function of degree j; below it,
  // ndu(j, r) holds the knot differences that the derivatives reuse.
  Eigen::MatrixXd ndu(p + 1, p + 1);
  Eigen::VectorXd left(p + 1), right(p + 1);
  ndu(0, 0) = 1;
  for (int j = 1; j <= p; ++j) {
    left[j] = u - knots[static_cast<std::size_t>(span + 1 - j)];
    right[j] = knots[static_cast<std::size_t>(span + j)] - u;
    double saved = 0;
    for (int r = 0; r < j; ++r) {
      ndu(j, r) = right[r + 1] + left[j - r];
      const double temp = ndu(r, j - 1) / ndu(j, r);
      ndu(r, j) = saved + right[r + 1] * temp;
      saved = left[j - r] * temp;
    }
    ndu(j, j) = saved;
  }

  out.setZero(nd + 1, p + 1);  // derivatives of order > p stay zero
  out.row(0) = ndu.col(p).transpose();

  // k-th derivative of N_{r,p} as a combination of the degree p-k functions;
  // the two rows of `a` alternate as coefficients of order k-1 and k.
  const int orders = std::min(nd, p);
  if (orders == 0) return span;
  Eigen::MatrixXd a(2, p + 1);
  for (int r = 0; r <= p; ++r) {
    int s1 = 0, s2 = 1;
    a(0, 0) = 1;
    for (int k = 1; k <= orders; ++k) {
      const int rk = r - k, pk = p - k;
      double d = 0;
      if (r >= k) {
        a(s2, 0) = a(s1, 0) / ndu(pk + 1, rk);
        d = a(s2, 0) * ndu(rk, pk);
      }
      const int j1 = rk >= -1 ? 1 : -rk;
      const int j2 = r - 1 <= pk ? k - 1 : p - r;
      for (int j = j1; j <= j2; ++j) {
        a(s2, j) = (a(s1, j) - a(s1, j - 1)) / ndu(pk + 1, rk + j);
        d += a(s2, j) * ndu(rk + j, pk);
      }
      if (r <= pk) {
        a(s2, k) = -a(s1, k - 1) / ndu(pk + 1, r);
        d += a(s2, k) * ndu(r, pk);
      }
      out(k, r) = d;
      std::swap(s1, s2);
    }
  }
  // The factors p! / (p - k)! common to each order.
  double factor = p;
  for (int k = 1; k <= orders; ++k) {
    out.row(k) *= factor;
    factor *= p - k;
  }
  return span;
}

// --- NurbsCurve --------------------------------------------------------------

Vec3 NurbsCurve::eval(double u) const {
  Eigen::MatrixXd N;
  return curvePoint(*this, u, N);
}

void NurbsCurve::eval(double u, int nd, std::vector<Vec3>& der) const {
  Eigen::MatrixXd N;
  const int first = basis.eval(u, nd, N) - basis.degree;
  const bool rational = !weights.empty();

  // Derivatives of the numerator A(u) = sum N_i w_i P_i and of the
  // denominator w(u) = sum N_i w_i.
  der.assign(static_cast<std::size_t>(nd + 1), Vec3::Zero());
  std::vector<double> w(rational ? der.size() : 0, 0.0);
  for (int k = 0; k <= nd; ++k) {
    for (int j = 0; j <= basis.degree; ++j) {
      const auto i = static_cast<std::size_t>(first + j);
      const double c = rational ? N(k, j) * weights[i] : N(k, j);
      der[k] += c * points[i];
      if (rational) w[k] += c;
    }
  }
  if (!rational) return;

  // Differentiating A = w C k times (Leibniz) and solving for C^(k).
  for (int k = 0; k <= nd; ++k) {
    for (int i = 1; i <= k; ++i) der[k] -= binomial(k, i) * w[i] * der[k - i];
    der[k] /= w[0];
  }
}

std::vector<Vec3> NurbsCurve::sample(int n) const {
  n = std::max(n, 2);
  std::vector<Vec3> polyline;
  polyline.reserve(static_cast<std::size_t>(n));
  Eigen::MatrixXd N;
  for (int i = 0; i < n; ++i) polyline.push_back(curvePoint(*this, sampleParameter(basis, i, n), N));
  return polyline;
}

// --- NurbsSurface ------------------------------------------------------------

Vec3 NurbsSurface::eval(double u, double v) const {
  Eigen::MatrixXd Nu, Nv;
  const int firstU = basisU.eval(u, 0, Nu) - basisU.degree;
  const int firstV = basisV.eval(v, 0, Nv) - basisV.degree;
  const bool rational = !weights.empty();
  Vec4 sum = Vec4::Zero();
  for (int a = 0; a <= basisU.degree; ++a) {
    for (int b = 0; b <= basisV.degree; ++b) {
      const std::size_t i = index(firstU + a, firstV + b);
      sum += Nu(0, a) * Nv(0, b) * lifted(points[i], rational ? weights[i] : 1.0);
    }
  }
  return unlifted(sum, rational);
}

void NurbsSurface::eval(double u, double v, int nd,
                        Eigen::Matrix<Vec3, Eigen::Dynamic, Eigen::Dynamic>& der) const {
  Eigen::MatrixXd Nu, Nv;
  const int firstU = basisU.eval(u, nd, Nu) - basisU.degree;
  const int firstV = basisV.eval(v, nd, Nv) - basisV.degree;
  const bool rational = !weights.empty();

  // Partial derivatives of the numerator A = sum N_i M_j w_ij P_ij and of the
  // denominator w = sum N_i M_j w_ij.
  der.resize(nd + 1, nd + 1);
  std::fill(der.data(), der.data() + der.size(), Vec3::Zero());
  Eigen::MatrixXd w = Eigen::MatrixXd::Zero(nd + 1, nd + 1);
  for (int a = 0; a <= basisU.degree; ++a) {
    for (int b = 0; b <= basisV.degree; ++b) {
      const std::size_t i = index(firstU + a, firstV + b);
      for (int k = 0; k <= nd; ++k) {
        for (int l = 0; l <= nd - k; ++l) {
          const double c = Nu(k, a) * Nv(l, b) * (rational ? weights[i] : 1.0);
          der(k, l) += c * points[i];
          w(k, l) += c;
        }
      }
    }
  }
  if (!rational) return;

  // Differentiating A = w S (Leibniz in both variables) and solving for the
  // derivative of S of the highest order; the lower ones are already final.
  for (int k = 0; k <= nd; ++k) {
    for (int l = 0; l <= nd - k; ++l) {
      for (int i = 0; i <= k; ++i) {
        for (int j = i == 0 ? 1 : 0; j <= l; ++j) {
          der(k, l) -= binomial(k, i) * binomial(l, j) * w(i, j) * der(k - i, l - j);
        }
      }
      der(k, l) /= w(0, 0);
    }
  }
}

TriMesh tessellate(const NurbsSurface& surface, int resU, int resV) {
  resU = std::max(resU, 2);
  resV = std::max(resV, 2);
  const BSplineBasis& basisU = surface.basisU;
  const BSplineBasis& basisV = surface.basisV;
  const bool rational = !surface.weights.empty();
  Eigen::MatrixXd N;

  // The v basis is the same for every row of vertices: evaluate it once.
  Eigen::MatrixXd Nv(resV, basisV.degree + 1);
  std::vector<int> firstV(static_cast<std::size_t>(resV));
  for (int j = 0; j < resV; ++j) {
    firstV[static_cast<std::size_t>(j)] =
        basisV.eval(sampleParameter(basisV, j, resV), 0, N) - basisV.degree;
    Nv.row(j) = N.row(0);
  }

  TriMesh mesh;
  mesh.points.reserve(static_cast<std::size_t>(resU) * static_cast<std::size_t>(resV));
  // Control points (homogeneous) of the isoparametric curve u = const: the
  // u direction is collapsed once per row instead of once per vertex.
  std::vector<Vec4> row(static_cast<std::size_t>(basisV.count()));
  for (int i = 0; i < resU; ++i) {
    const int firstU = basisU.eval(sampleParameter(basisU, i, resU), 0, N) - basisU.degree;
    for (std::size_t c = 0; c < row.size(); ++c) {
      row[c].setZero();
      for (int a = 0; a <= basisU.degree; ++a) {
        const std::size_t index = static_cast<std::size_t>(firstU + a) * row.size() + c;
        row[c] += N(0, a) * lifted(surface.points[index], rational ? surface.weights[index] : 1.0);
      }
    }
    for (int j = 0; j < resV; ++j) {
      Vec4 sum = Vec4::Zero();
      for (int b = 0; b <= basisV.degree; ++b) {
        sum += Nv(j, b) * row[static_cast<std::size_t>(firstV[static_cast<std::size_t>(j)] + b)];
      }
      mesh.points.push_back(unlifted(sum, rational));
    }
  }

  mesh.triangles.reserve(2 * static_cast<std::size_t>(resU - 1) * static_cast<std::size_t>(resV - 1));
  const auto vertex = [resV](int i, int j) { return static_cast<Index>(i * resV + j); };
  for (int i = 0; i + 1 < resU; ++i) {
    for (int j = 0; j + 1 < resV; ++j) {
      mesh.triangles.push_back({vertex(i, j), vertex(i, j + 1), vertex(i + 1, j)});
      mesh.triangles.push_back({vertex(i + 1, j), vertex(i, j + 1), vertex(i + 1, j + 1)});
    }
  }
  return mesh;
}

// --- .bzr --------------------------------------------------------------------

namespace {
constexpr int kMaxBzrDegree = 64;
}

NurbsSurface readBZR(std::string_view data) {
  detail::Scanner in(data);
  int n = 0, m = 0;
  if (!(in.parse(n) && in.parse(m)) || n < 1 || m < 1) {
    throw Error("BZR: expected the two degrees (>= 1) of the surface");
  }
  // Evaluation works on (degree + 1)^2 numbers per point: a degree in the
  // thousands, which a small file can announce, would ask for gigabytes.
  if (n > kMaxBzrDegree || m > kMaxBzrDegree) {
    throw Error("BZR: degrees above " + std::to_string(kMaxBzrDegree) + " are not supported");
  }
  // A control point takes at least 6 bytes ("0 0 0 "); checking the count
  // against the size of the data keeps corrupt degrees from allocating much.
  const std::uint64_t count = (std::uint64_t{0} + n + 1) * (std::uint64_t{0} + m + 1);
  const auto tooFew = [&] { return Error("BZR: expected " + std::to_string(count) + " control points"); };
  if (count > (in.rest().size() + 1) / 6) throw tooFew();

  NurbsSurface surface;
  surface.basisU = BSplineBasis::bezier(n);
  surface.basisV = BSplineBasis::bezier(m);
  surface.points.resize(static_cast<std::size_t>(count));
  for (Vec3& p : surface.points) {
    if (!(in.parse(p.x()) && in.parse(p.y()) && in.parse(p.z()))) throw tooFew();
    if (!p.allFinite()) throw Error("BZR: a control point has a coordinate that is not a finite number");
  }
  return surface;
}

std::string writeBZR(const NurbsSurface& surface) {
  // Bézier = a single segment whose knots all sit at the two ends of the
  // domain (where exactly does not affect the shape).
  const auto isBezier = [](const BSplineBasis& basis) {
    return basis.count() == basis.degree + 1 && basis.knots.front() == basis.lo() &&
           basis.knots.back() == basis.hi();
  };
  if (!isBezier(surface.basisU) || !isBezier(surface.basisV) || !surface.weights.empty()) {
    throw Error("BZR: only non-rational Bézier surfaces can be written");
  }
  // What readBZR() takes back.
  if (surface.basisU.degree < 1 || surface.basisV.degree < 1) {
    throw Error("BZR: the degrees must be at least 1");
  }
  if (surface.points.size() != std::size_t(surface.basisU.degree + 1) * std::size_t(surface.basisV.degree + 1)) {
    throw Error("BZR: the surface does not have (degree + 1) x (degree + 1) control points");
  }
  std::string out = std::to_string(surface.basisU.degree) + ' ' + std::to_string(surface.basisV.degree) + '\n';
  for (const Vec3& p : surface.points) {
    for (int axis = 0; axis < 3; ++axis) {
      detail::appendNumber(out, p[axis]);
      out += axis < 2 ? ' ' : '\n';
    }
  }
  return out;
}

}  // namespace af
