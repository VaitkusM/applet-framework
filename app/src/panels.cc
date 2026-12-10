#include <af/panels.hh>

#include <imgui.h>

#include <algorithm>
#include <cfloat>

namespace af::panels {

bool display(Style& style, std::span<const char* const> fields) {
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
  ImGui::SameLine();
  changed |= ImGui::Checkbox("Control net", &style.handles);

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
      style.rangeMode = RangeMode(mode);
      changed = true;
    }
    if (style.rangeMode == RangeMode::Robust) {
      static constexpr double kMin = 0.001, kMax = 0.5;
      changed |= ImGui::SliderScalar("Cutoff ratio", ImGuiDataType_Double, &style.cutoff, &kMin, &kMax, "%.3f");
      ImGui::SetItemTooltip("Fraction of extreme values ignored at each end of the range");
    } else if (style.rangeMode == RangeMode::Manual) {
      double range[2] = {style.range.min, style.range.max};
      if (ImGui::InputScalarN("Min / max", ImGuiDataType_Double, range, 2, nullptr, nullptr, "%.5g")) {
        style.range = {std::min(range[0], range[1]), std::max(range[0], range[1])};
        changed = true;
      }
    }
    changed |= ImGui::SliderInt("Iso-lines", &style.isolines, 0, 40);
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

void help(const char* text) {
  if (ImGui::CollapsingHeader("Help")) ImGui::TextWrapped("%s", text);
}

}  // namespace af::panels
