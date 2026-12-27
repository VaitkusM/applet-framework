#include <af/panels.hh>

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <vector>

namespace af::panels {

bool display(Style& style, std::span<const char* const> fields, bool controlNetToggle, const Scene* scene) {
  static constexpr const char* kDefaultFields[] = {"mean", "gauss"};
  if (fields.empty()) fields = kDefaultFields;
  bool changed = false;
  // An ID scope of its own: the applet may have widgets with the same labels
  // ("Field", "Iso-lines", ...) elsewhere in the window.
  ImGui::PushID("af::panels::display");

  static constexpr const char* kShadings[] = {"Plain", "Scalar field", "Slicing", "Isophotes", "Environment"};
  int shading = int(style.shading);
  if (ImGui::Combo("Shading", &shading, kShadings, IM_ARRAYSIZE(kShadings))) {
    style.shading = Shading(shading);
    changed = true;
  }
  changed |= ImGui::Checkbox("Solid", &style.solid);
  ImGui::SameLine();
  changed |= ImGui::Checkbox("Wireframe", &style.wireframe);
  if (controlNetToggle) {
    ImGui::SameLine();
    changed |= ImGui::Checkbox("Control net", &style.handles);
  }

  if (style.shading == Shading::Field) {
    if (ImGui::BeginCombo("Field", style.field.c_str())) {
      for (const char* field : fields)
        if (ImGui::Selectable(field, style.field == field)) {
          style.field = field;
          changed = true;
        }
      ImGui::EndCombo();
    }
    static constexpr const char* kColormaps[] = {"Blue - green - red", "Viridis"};
    int colormap = int(style.colormap);
    if (ImGui::Combo("Colours", &colormap, kColormaps, IM_ARRAYSIZE(kColormaps))) {
      style.colormap = Colormap(colormap);
      changed = true;
    }
    static constexpr const char* kRangeModes[] = {"Robust (symmetric)", "Min - max", "Manual"};
    int mode = int(style.rangeMode);
    if (ImGui::Combo("Range", &mode, kRangeModes, IM_ARRAYSIZE(kRangeModes))) {
      // A manual range starts from the one that was shown.
      if (RangeMode(mode) == RangeMode::Manual && style.rangeMode != RangeMode::Manual && scene)
        style.range = scene->fieldRange(style);
      style.rangeMode = RangeMode(mode);
      changed = true;
    }
    if (style.rangeMode == RangeMode::Robust) {
      static constexpr double kMin = 0.001, kMax = 0.5;
      changed |= ImGui::SliderScalar("Cutoff ratio", ImGuiDataType_Double, &style.cutoff, &kMin, &kMax, "%.3f",
                                     ImGuiSliderFlags_AlwaysClamp);
      ImGui::SetItemTooltip("Fraction of extreme values ignored at each end of the range");
    } else if (style.rangeMode == RangeMode::Manual) {
      double range[2] = {style.range.min, style.range.max};
      if (ImGui::InputScalarN("Min / max", ImGuiDataType_Double, range, 2, nullptr, nullptr, "%.5g")) {
        style.range = {std::min(range[0], range[1]), std::max(range[0], range[1])};
        changed = true;
      }
    }
    changed |= ImGui::SliderInt("Iso-lines", &style.isolines, 0, 40, "%d", ImGuiSliderFlags_AlwaysClamp);
    static constexpr const char* kBandings[] = {"Continuous", "Quantized", "Striped"};
    int banding = int(style.banding);
    if (ImGui::Combo("Scale", &banding, kBandings, IM_ARRAYSIZE(kBandings))) {
      style.banding = Banding(banding);
      changed = true;
    }
    ImGui::SetItemTooltip("How the colours follow the field. Steps show unevenness that a smooth map hides\n"
                          "(P. Salvi, On the visualization of curvature, 2025).\n"
                          "Continuous: the colour map.\n"
                          "Quantized: n colours of the map, each for an n-th of the range.\n"
                          "Striped: white and blue in turn, n pairs across the range and on beyond it.\n"
                          "Quantized and striped maps are not shaded by the light.");
    if (style.banding != Banding::Continuous) {
      changed |= ImGui::SliderInt("Steps", &style.bands, limits::kMinBands, 64, "%d", ImGuiSliderFlags_AlwaysClamp);
      ImGui::SetItemTooltip(style.banding == Banding::Quantized
                                ? "n: the number of colours. A colour is for (max - min) / n of the field."
                                : "n: the number of white-and-blue pairs across the range. The colour changes every\n"
                                  "(max - min) / (2 n) of the field.");
    }
  } else if (style.shading == Shading::Slicing) {
    double direction[3] = {style.slicingDirection.x(), style.slicingDirection.y(), style.slicingDirection.z()};
    if (ImGui::InputScalarN("Direction", ImGuiDataType_Double, direction, 3, nullptr, nullptr, "%.3f")) {
      const Vec3 d(direction[0], direction[1], direction[2]);
      if (d.norm() > 0) {  // a zero vector has no direction: keep the old one
        style.slicingDirection = d.normalized();
        changed = true;
      }
    }
    static constexpr double kMin = 0.0, kMax = DBL_MAX;
    changed |= ImGui::DragScalar("Density", ImGuiDataType_Double, &style.slicingScale,
                                 float(std::max(style.slicingScale * 0.01, 1e-9)), &kMin, &kMax, "%.6g");
    ImGui::SetItemTooltip("Stripe pairs per unit length");
  }
  // What is estimated from the triangles: the curvatures, and the normals of the reflection maps.
  const bool curvature = style.shading == Shading::Field && (style.field == "mean" || style.field == "gauss");
  if (curvature || style.shading == Shading::Isophotes || style.shading == Shading::Environment) {
    changed |= ImGui::SliderInt("Smoothing", &style.smoothing, 0, limits::kMaxSmoothing, "%d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetItemTooltip(curvature ? "Laplace smoothing of the curvature computed from the mesh: the number of passes, in each\n"
                                      "of which every vertex gets the mean of its value and the mean of its neighbours'.\n"
                                      "It takes the noise of the estimate away, and flattens sharp features with it.\n"
                                      "0: the estimate as it is. (A curvature that is not estimated from the mesh is not smoothed.)"
                                    : "Laplace smoothing of the normals estimated from the mesh, which the map reflects in:\n"
                                      "the number of passes, in each of which every vertex gets the mean of its normal and\n"
                                      "the mean of its neighbours'. 0: the normals as they are. (Normals that are not\n"
                                      "estimated from the mesh are not smoothed.)");
  }
  ImGui::PopID();
  return changed;
}

bool color(const char* label, Vec3& value) {
  float rgb[3] = {float(value.x()), float(value.y()), float(value.z())};
  if (!ImGui::ColorEdit3(label, rgb, ImGuiColorEditFlags_NoInputs)) return false;
  value = Vec3(rgb[0], rgb[1], rgb[2]);
  return true;
}

bool opacity(const char* label, double& value) {
  static constexpr double kMin = 0.0, kMax = 1.0;
  return ImGui::SliderScalar(label, ImGuiDataType_Double, &value, &kMin, &kMax, "%.2f", ImGuiSliderFlags_AlwaysClamp);
}

bool markers(Style& style) {
  ImGui::PushID("af::panels::markers");
  bool changed = ImGui::Checkbox("Spheres and cylinders", &style.solidMarkers);
  ImGui::SetItemTooltip("Draw control points as small spheres, control nets and curves as thin cylinders");
  changed |= ImGui::SliderFloat("Point size", &style.pointSize, limits::kMinPointSize, limits::kMaxPointSize,
                                "%.0f px", ImGuiSliderFlags_AlwaysClamp);
  changed |= ImGui::SliderFloat("Net width", &style.netWidth, limits::kMinLineWidth, limits::kMaxLineWidth,
                                "%.1f px", ImGuiSliderFlags_AlwaysClamp);
  changed |= ImGui::SliderFloat("Curve width", &style.curveScale, limits::kMinCurveScale, limits::kMaxCurveScale,
                                "x %.2f", ImGuiSliderFlags_AlwaysClamp);
  changed |= opacity("Marker opacity", style.markerOpacity);
  ImGui::SetItemTooltip("Opacity of control points, control nets and curves");
  ImGui::PopID();
  return changed;
}

bool appearance(Style& style) {
  bool changed = markers(style);
  ImGui::PushID("af::panels::appearance");
  changed |= opacity("Surface opacity", style.surfaceOpacity);
  changed |= color("Surface", style.color);
  ImGui::SameLine();
  changed |= color("Points", style.pointColor);
  ImGui::SameLine();
  changed |= color("Net", style.netColor);
  ImGui::PopID();
  return changed;
}

bool objects(Scene& scene) {
  bool changed = false;
  for (const auto& object : scene.objects) {
    ImGui::PushID(object.get());
    changed |= ImGui::Checkbox(object->name.c_str(), &object->visible);
    ImGui::PopID();
  }
  return changed;
}

Rect plot(const char* id, std::span<const PlotLine> lines, Range x, Range y, ImVec2 size, const Vec3& background) {
  if (size.x <= 0) size.x = std::max(ImGui::GetContentRegionAvail().x, 1.0f);
  size.y = std::max(size.y, 1.0f);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const Rect box{origin.x, origin.y, size.x, size.y};
  ImGui::InvisibleButton(id, size);
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const auto color = [](const Vec3& c) {
    return ImGui::GetColorU32(ImVec4(float(c.x()), float(c.y()), float(c.z()), 1.0f));
  };
  const ImVec2 corner(origin.x + size.x, origin.y + size.y);
  draw->AddRectFilled(origin, corner, color(background));
  const double width = x.max - x.min, height = y.max - y.min;
  if (!(width > 0) || !(height > 0)) return box;
  draw->PushClipRect(origin, corner, true);
  std::vector<ImVec2> path;
  for (const PlotLine& line : lines) {
    path.clear();
    const auto flush = [&] {
      if (path.size() > 1) draw->AddPolyline(path.data(), int(path.size()), color(line.color), ImDrawFlags_None, line.width);
      path.clear();
    };
    for (const Vec2& p : line.points) {
      // A value that is no number breaks the line there.
      if (!p.allFinite()) {
        flush();
        continue;
      }
      // (Far outside the box the coordinates are cut off: the clip rectangle
      // hides the difference, and the renderer gets no absurd numbers.)
      const double px = std::clamp((p.x() - x.min) / width, -10.0, 11.0);
      const double py = std::clamp((p.y() - y.min) / height, -10.0, 11.0);
      path.emplace_back(origin.x + float(px) * size.x, origin.y + float(1.0 - py) * size.y);
    }
    flush();
  }
  draw->PopClipRect();
  return box;
}

void help(const char* text) {
  if (ImGui::CollapsingHeader("Help")) ImGui::TextWrapped("%s", text);
}

}  // namespace af::panels
