// App: the base class of every applet.
//
// Derive from it, override the hooks you need, and hand the class to AF_MAIN:
//
//   #include <af/af.hh>
//
//   struct Hello : af::App {
//     void setup() override {
//       scene.add<af::MeshObject>("mesh", makeMesh());
//       fitView();
//     }
//     void gui() override {
//       if (beginSidebar("Hello")) {
//         af::panels::display(style);
//         endSidebar();
//       }
//     }
//   };
//   AF_MAIN(Hello)
//
// The App owns a Scene, a main View filling the window, a Style and a
// HandleEditor, and each frame draws the scene into the view.  It renders on
// demand: when nothing happens, no frames are drawn and the applet uses no
// CPU or GPU time.  Call requestRedraw() after changing something outside of
// the hooks below (they redraw automatically).
#pragma once

#include <af/edit.hh>
#include <af/platform.hh>
#include <af/scene.hh>

#include <imgui.h>

#include <functional>
#include <memory>
#include <string>

struct GLFWwindow;

namespace af {

class App {
public:
  struct Config {
    std::string title = "Applet";      // window title (desktop)
    int width = 1280, height = 800;    // initial window size (desktop)
    Vec3 background{0.2, 0.2, 0.2};    // of the main view
    // The font of the interface.  Compact: Dear ImGui's own, of fixed pitch,
    // which has the letters of Western European languages (Basic Latin and
    // Latin-1); a letter it lacks is taken from the text font.  Text: a
    // proportional font (DejaVu Sans) for all of it, with Latin Extended-A,
    // Greek, arrows, mathematical operators and geometric shapes — for an
    // interface in a language such as Hungarian, or one that sets formulas.
    enum class Font { Compact, Text };
    Font font = Font::Compact;
  };

  App();
  explicit App(Config config);
  virtual ~App();
  App(const App&) = delete;
  App& operator=(const App&) = delete;

  // --- State, free to use from the hooks ---------------------------------------
  Config config;
  Scene scene;          // drawn into `view` every frame
  View view;            // the main view; its rectangle is set by the App
  Style style;          // how the scene is shown in the main view
  HandleEditor editor;  // picking and dragging of handles in the main view

  // --- Hooks ---------------------------------------------------------------------
  // Called once, when the window and the GL context exist.
  virtual void setup() {}
  // Called every frame to build the Dear ImGui interface.
  virtual void gui() {}
  // Called every frame after the scene has been drawn into the main view, for
  // custom drawing with the renderer (which is directed at the main view).
  virtual void draw(Renderer& /*renderer*/) {}
  // Called for each key pressed while no text field has the focus.  Modifier
  // state is available from ImGui::GetIO().
  virtual void onKey(ImGuiKey /*key*/) {}
  // Called with files dropped onto the applet, named at start-up (`?file=URL`
  // in the browser, command-line arguments on the desktop) or sent by the
  // script command "file.load".  It may throw if the file cannot be used: the
  // message is shown to the user, or returned to the script.
  virtual void onFile(File /*file*/) {}
  // Called after the user has dragged a handle of `object` (once per mouse
  // move), before the frame is drawn.
  virtual void onEdit(Object& /*object*/, std::size_t /*handle*/) {}
  // The style the scene is drawn with in the main view: `style`, unless an
  // applet temporarily shows something else (and wants `style` left alone).
  virtual const Style& sceneStyle() const { return style; }

  // --- Services --------------------------------------------------------------------
  // Open the window and run until it is closed (the browser never returns).
  int run(int argc, char** argv);

  Renderer& renderer() { return *renderer_; }
  // Draw another frame soon.
  void requestRedraw();
  // Frame the whole scene in the main view.  The fit is made when the next
  // frame is laid out, so it is right even before the size of the view is
  // known (in setup()) or while the sidebar is appearing.
  void fitView();
  // Show a message for a few seconds at the bottom of the main view, and log it.
  void status(std::string message);

  // A panel docked to the left edge, for the applet's controls.  Use like an
  // ImGui window: call endSidebar() only if beginSidebar() returned true.
  // The main view shrinks to the area beside it.  The user can hide it.
  bool beginSidebar(const char* title);
  void endSidebar();

  // An additional view embedded in the current ImGui window, filling the
  // remaining space.  `view` must outlive the frame; `draw` is called later
  // in the frame with the renderer directed at the view, already cleared to
  // `background`.  Mouse navigation of `view` is handled here.  The view is
  // not clipped by a scrolling parent: give it a window (or child) of its own.
  // Returns true if the pointer is over the view.
  bool viewWidget(View& view, const Vec3& background, std::function<void(Renderer&)> draw);

  // Take a picture of the window: `done` receives it as an encoded PNG image
  // at the end of the next frame.  Safe to call from any hook, for example
  // from a menu item:  capture([](std::string png) { platform::saveFile("view.png", png); });
  void capture(std::function<void(std::string png)> done);
  // The same for a part of the window: `region` in logical pixels (as a
  // View's rectangle, or the one a panel reports), clipped to the window.
  // Nothing is delivered for a region that lies outside of it.
  void capture(std::function<void(std::string png)> done, const Rect& region);
  // Render one frame immediately, regardless of pending events.  Must not be
  // called from a hook (a frame is being built there): throws af::Error.
  void renderFrame();
  // Render a frame and return it as an encoded PNG image.  For use between
  // frames (script commands); from a hook use capture().  Throws af::Error
  // if called from a hook.
  std::string screenshot();
  // Number of frames rendered so far.
  std::uint64_t frameCount() const { return frames_; }

private:
  struct Impl;
  void frame();                 // one iteration of the main loop
  void registerCommands();      // the built-in script commands (app_commands.cc)

  std::unique_ptr<Impl> impl_;
  std::unique_ptr<Renderer> renderer_;
  std::uint64_t frames_ = 0;
};

}  // namespace af

// Defines main() for an applet class.  The application object is static
// because the browser's main loop outlives main().
#define AF_MAIN(AppClass)            \
  int main(int argc, char** argv) {  \
    static AppClass app;             \
    return app.run(argc, argv);      \
  }
