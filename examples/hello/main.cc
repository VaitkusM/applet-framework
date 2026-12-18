// hello — the smallest useful applet: a torus knot tube with the standard
// display options.  Copy this file to start your own applet.
#include <af/af.hh>

#include <cmath>

namespace {

// A tube around a (p, q) torus knot, as a closed triangle mesh.
af::TriMesh makeKnot(int p, int q, int segments = 400, int sides = 24) {
  using af::Vec3;
  const double tau = 6.283185307179586;
  const auto center = [&](double t) {
    const double r = 2.0 + std::cos(q * t);
    return Vec3(r * std::cos(p * t), r * std::sin(p * t), -std::sin(q * t));
  };
  af::TriMesh mesh;
  for (int i = 0; i < segments; ++i) {
    const double t = tau * i / segments;
    const Vec3 c = center(t);
    // A frame around the curve: tangent by central differences, normal
    // pointing away from the knot's axis.
    const Vec3 tangent = (center(t + 1e-4) - center(t - 1e-4)).normalized();
    const Vec3 normal = (c - tangent * tangent.dot(c)).normalized();
    const Vec3 binormal = tangent.cross(normal);
    for (int j = 0; j < sides; ++j) {
      const double a = tau * j / sides;
      mesh.points.push_back(c + 0.4 * (std::cos(a) * normal + std::sin(a) * binormal));
    }
  }
  const auto index = [&](int i, int j) { return af::Index((i % segments) * sides + j % sides); };
  for (int i = 0; i < segments; ++i)
    for (int j = 0; j < sides; ++j) {
      // Counter-clockwise seen from outside the tube.
      mesh.triangles.push_back({index(i, j), index(i, j + 1), index(i + 1, j)});
      mesh.triangles.push_back({index(i + 1, j), index(i, j + 1), index(i + 1, j + 1)});
    }
  return mesh;
}

}  // namespace

class Hello : public af::App {
  int p_ = 2, q_ = 3;

  // An optional second view of the same scene, with its own camera and style.
  bool showSecondView_ = false;
  af::View secondView_;
  af::Style secondStyle_;

  void rebuild() {
    scene.clear();
    scene.add<af::MeshObject>("knot", makeKnot(p_, q_));
  }

  // Called once the window exists: create the scene.
  void setup() override {
    style.shading = af::Shading::Field;  // colour by mean curvature
    rebuild();
    fitView();
    secondStyle_.shading = af::Shading::Isophotes;
    secondView_.camera.orthographic = true;
    secondView_.camera.lookAlong({0, 0, -1}, {0, 1, 0});
    secondView_.fit(scene.bounds());
  }

  void onKey(ImGuiKey key) override {
    if (key == ImGuiKey_V) showSecondView_ = !showSecondView_;
  }

  // Called every frame: build the user interface with Dear ImGui.
  void gui() override {
    if (beginSidebar("Hello")) {
      ImGui::TextWrapped("Drag to rotate, right-drag to pan, scroll to zoom.");
      ImGui::SeparatorText("Torus knot");
      // (AlwaysClamp: a slider also takes a typed value, on a double-click.)
      bool changed = ImGui::SliderInt("p", &p_, 1, 7, "%d", ImGuiSliderFlags_AlwaysClamp);
      changed |= ImGui::SliderInt("q", &q_, 1, 7, "%d", ImGuiSliderFlags_AlwaysClamp);
      if (changed) rebuild();
      ImGui::SeparatorText("Display");
      af::panels::display(style, {}, true, &scene);
      ImGui::Checkbox("Second view (V)", &showSecondView_);
      ImGui::SeparatorText("Appearance");
      af::panels::appearance(style);
      af::panels::color("Background", config.background);
      endSidebar();
    }

    // Any ImGui window can host a view: here the same scene from the top, as
    // isophotes.  The view has its own camera, navigated like the main one.
    if (showSecondView_) {
      ImGui::SetNextWindowSize({360, 320}, ImGuiCond_FirstUseEver);
      ImGui::SetNextWindowPos({ImGui::GetMainViewport()->WorkSize.x - 380, 20}, ImGuiCond_FirstUseEver);
      if (ImGui::Begin("Top view (isophotes)", &showSecondView_)) {
        viewWidget(secondView_, {0.1, 0.1, 0.12}, [this](af::Renderer& renderer) {
          scene.draw(renderer, secondView_, secondStyle_);
        });
      }
      ImGui::End();
    }
  }
};

AF_MAIN(Hello)
