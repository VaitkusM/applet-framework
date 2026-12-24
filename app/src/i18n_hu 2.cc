// Hungarian for the framework's own texts: those of the panels (panels.cc)
// and of the application (app.cc).  The keys are the English texts, letter
// for letter as the code has them.
#include "i18n_tables.hh"

namespace af::detail {

std::span<const std::pair<const char*, const char*>> hungarian() {
  static constexpr std::pair<const char*, const char*> kTable[] = {
      // --- panels::display -------------------------------------------------------------
      {"Shading", "Árnyalás"},
      {"Plain", "Egyszerű"},
      {"Scalar field", "Skalármező"},
      {"Slicing", "Szeletelés"},
      {"Isophotes", "Izofóták"},
      {"Environment", "Környezetleképezés"},
      {"Solid", "Tömör"},
      {"Wireframe", "Drótváz"},
      {"Control net", "Kontrollháló"},
      {"Field", "Mező"},
      {"mean", "Átlaggörbület"},
      {"gauss", "Gauss-görbület"},
      {"Colours", "Színskála"},
      {"Blue - green - red", "Kék - zöld - piros"},
      {"Range", "Tartomány"},
      {"Robust (symmetric)", "Robusztus (szimm.)"},
      {"Min - max", "Min. - max."},
      {"Manual", "Kézi"},
      {"Cutoff ratio", "Levágási arány"},
      {"Fraction of extreme values ignored at each end of the range",
       "A szélső értékek figyelmen kívül hagyott hányada a tartomány mindkét végén"},
      {"Min / max", "Min. / max."},
      {"Iso-lines", "Szintvonalak"},
      {"Direction", "Irány"},
      {"Density", "Sűrűség"},
      {"Stripe pairs per unit length", "Csíkpárok száma egységnyi hosszon"},
      {"Smoothing", "Simítás"},
      {"Laplace smoothing of the curvature computed from the mesh: the number of passes, in each\n"
       "of which every vertex gets the mean of its value and the mean of its neighbours'.\n"
       "It takes the noise of the estimate away, and flattens sharp features with it.\n"
       "0: the estimate as it is. (A curvature that is not estimated from the mesh is not smoothed.)",
       "A hálóból számított görbület Laplace-simítása: a lépések száma. Minden lépésben\n"
       "minden csúcs a saját értékének és a szomszédai átlagának a közepét kapja.\n"
       "Eltünteti a becslés zaját, de vele együtt az éles részleteket is elsimítja.\n"
       "0: a becslés változatlanul. (A nem a hálóból becsült görbületet nem simítja.)"},
      {"Laplace smoothing of the normals estimated from the mesh, which the map reflects in:\n"
       "the number of passes, in each of which every vertex gets the mean of its normal and\n"
       "the mean of its neighbours'. 0: the normals as they are. (Normals that are not\n"
       "estimated from the mesh are not smoothed.)",
       "A hálóból becsült normálisok Laplace-simítása (a leképezés ezeken tükröződik):\n"
       "a lépések száma. Minden lépésben minden csúcs a saját normálisának és a szomszédai\n"
       "átlagának a közepét kapja. 0: a normálisok változatlanul. (A nem a hálóból\n"
       "becsült normálisokat nem simítja.)"},

      // --- panels::markers, appearance, help -------------------------------------------
      {"Spheres and cylinders", "Gömbök és hengerek"},
      {"Draw control points as small spheres, control nets and curves as thin cylinders",
       "A kontrollpontok kis gömbként, a kontrollhálók és a görbék vékony hengerként jelennek meg"},
      {"Point size", "Pontméret"},
      {"Net width", "Hálóvastagság"},
      {"Curve width", "Görbevastagság"},
      {"Marker opacity", "Jelölők opacitása"},
      {"Opacity of control points, control nets and curves",
       "A kontrollpontok, a kontrollhálók és a görbék átlátszatlansága"},
      {"Surface opacity", "Felület opacitása"},
      {"Surface", "Felület"},
      {"Points", "Pontok"},
      {"Net", "Háló"},
      {"Help", "Súgó"},

      // --- App -------------------------------------------------------------------------
      {"Show %s", "%s megjelenítése"},
      {"Internal error: %s", "Belső hiba: %s"},
      {"Cannot load %s: %s", "A(z) %s nem tölthető be: %s"},
      {"The window system could not be initialised.", "Az ablakkezelő rendszert nem sikerült elindítani."},
      {"This applet needs WebGL 2 (OpenGL 3.3 on the desktop), which is not available here.",
       "Ehhez az applethez WebGL 2 (asztali gépen OpenGL 3.3) szükséges, amely itt nem érhető el."},
      {"The renderer could not be set up: %s", "A megjelenítőt nem sikerült előkészíteni: %s"},
  };
  return kTable;
}

}  // namespace af::detail
