#include <af/app.hh>

#include <af/commands.hh>
#include <af/gl.hh>
#include <af/i18n.hh>

#include <GLFW/glfw3.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <stb_image_write.h>

#if defined(__EMSCRIPTEN__)
#  include <GLFW/emscripten_glfw3.h>
#  include <emscripten.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <initializer_list>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

extern "C" const unsigned char af_asset_text_font[];
extern "C" const unsigned int af_asset_text_font_size;

namespace af {
namespace {

// After the last input event, keep drawing for this long so that Dear ImGui's
// delayed reactions (tooltips, fading highlights) still appear.
constexpr double kSettleSeconds = 0.6;
constexpr double kStatusSeconds = 4.0;
constexpr double kNever = std::numeric_limits<double>::infinity();

// GLFW callbacks carry no user data that is safe to use alongside Dear ImGui's
// backend, and there is exactly one application per process.
App* theApp = nullptr;

// Pixels per em of the fonts, before the scale of the monitor.  The text
// font is drawn larger in its em than the compact one: set a little smaller,
// its letters come out the same height (and the lines somewhat closer).
constexpr float kCompactFontSize = 15.0f, kTextFontSize = 14.0f;

// A message with its parts put in: each "%s" of `pattern` — a text that has
// been through tr() — gives way to the next of `parts`.  (Not printf: a
// translation is data, and must not be able to ask for more than there is.)
std::string fill(std::string_view pattern, std::initializer_list<std::string_view> parts) {
  std::string message;
  auto part = parts.begin();
  for (std::size_t from = 0; from < pattern.size();) {
    const std::size_t at = pattern.find("%s", from);
    message += pattern.substr(from, at - from);
    if (at == std::string_view::npos) break;
    if (part != parts.end()) message += *part++;
    from = at + 2;
  }
  return message;
}

}  // namespace

struct App::Impl {
  GLFWwindow* window = nullptr;

  // Render on demand.
  bool redraw = true;        // a frame was requested explicitly
  double lastActivity = 0;   // time of the last input event
  double wakeAt = kNever;    // time of the next scheduled frame (status expiry)

  // Sidebar.
  bool sidebarOpen = true;        // user's choice
  bool sidebarShown = false;      // drawn this frame
  bool sidebarWasShown = false;   // drawn in the previous frame
  float sidebarWidth = 340.0f;

  std::string statusText;
  double statusUntil = 0;

  // Extra views requested by viewWidget() this frame.  A deque keeps element
  // addresses stable; they are handed to ImGui draw callbacks.
  struct SubView {
    App* app;
    View* view;
    Vec3 background;
    std::function<void(Renderer&)> draw;
  };
  std::deque<SubView> subViews;
  // True while the interface is built in a frame whose click is passed to it
  // as a Ctrl+click (see drawFrame).
  bool typingClick = false;

  float framebufferScale = 1.0f;
  int framebufferHeight = 1;

  bool inFrame = false;  // between NewFrame and the end of drawFrame
  int fitFrames = 0;     // fit the main view in this many coming frames
  // Pictures requested with capture(): who gets them, and of which part of
  // the window (nothing: all of it).
  struct Capture {
    std::function<void(std::string)> done;
    std::optional<Rect> region;
  };
  std::vector<Capture> captures;

  std::function<void(File)> deliver;  // hands a file to App::onFile, reporting errors

  void drawFrame(App& app);
  std::string readPixels(const std::optional<Rect>& region = std::nullopt) const;
  static void drawSubView(const ImDrawList*, const ImDrawCmd* command);
};

App::App() : App(Config{}) {}
App::App(Config c) : config(std::move(c)), impl_(std::make_unique<Impl>()) {}

App::~App() {
  if (!impl_->window) return;
  // GL objects must go while the context is still alive.
  scene.clear();
  renderer_.reset();
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();
  glfwDestroyWindow(impl_->window);
  glfwTerminate();
  theApp = nullptr;
}

void App::requestRedraw() {
  impl_->redraw = true;
#if !defined(__EMSCRIPTEN__)
  if (impl_->window) glfwPostEmptyEvent();  // wake glfwWaitEvents
#endif
}

void App::fitView() {
  // Two frames: the sidebar's width is only known after the first.
  impl_->fitFrames = 2;
  requestRedraw();
}

void App::capture(std::function<void(std::string)> done, const Rect& region) {
  impl_->captures.push_back({std::move(done), region});
  requestRedraw();
}

void App::capture(std::function<void(std::string)> done) {
  impl_->captures.push_back({std::move(done), std::nullopt});
  requestRedraw();
}

void App::status(std::string message) {
  std::printf("%s\n", message.c_str());
  std::fflush(stdout);
  impl_->statusText = std::move(message);
  if (impl_->window) {
    impl_->statusUntil = glfwGetTime() + kStatusSeconds;
    impl_->wakeAt = impl_->statusUntil;  // one more frame to erase it
  }
  requestRedraw();
}

// --- GUI helpers ------------------------------------------------------------------

bool App::beginSidebar(const char* title) {
  Impl& s = *impl_;
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  if (!s.sidebarOpen) {
    // A small button in the corner brings the sidebar back.
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::Begin("##af-sidebar-toggle", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushID(title);
    if (ImGui::Button(">")) s.sidebarOpen = true;
    ImGui::PopID();
    ImGui::SetItemTooltip("%s", fill(tr("Show %s"), {title}).c_str());
    ImGui::End();
    return false;
  }
  // Pinned to the left edge at full height; only the width can be changed.
  const float height = viewport->WorkSize.y;
  ImGui::SetNextWindowPos(viewport->WorkPos);
  ImGui::SetNextWindowSize({s.sidebarWidth, height});
  ImGui::SetNextWindowSizeConstraints({180.0f, height}, {std::max(180.0f, 0.7f * viewport->WorkSize.x), height});
  const bool visible = ImGui::Begin(title, &s.sidebarOpen,
                                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus);
  s.sidebarWidth = ImGui::GetWindowWidth();
  s.sidebarShown = true;
  if (!visible) {
    ImGui::End();
    return false;
  }
  // Leave room for the labels to the right of the widgets.
  ImGui::PushItemWidth(0.55f * ImGui::GetWindowWidth());
  return true;
}

void App::endSidebar() {
  ImGui::PopItemWidth();
  ImGui::End();
}

bool App::viewWidget(View& subView, const Vec3& background, std::function<void(Renderer&)> draw) {
  const ImVec2 position = ImGui::GetCursorScreenPos();
  ImVec2 size = ImGui::GetContentRegionAvail();
  size.x = std::max(size.x, 16.0f);
  size.y = std::max(size.y, 16.0f);
  subView.rect = {position.x, position.y, size.x, size.y};

  // An invisible button claims the mouse over the view, so that dragging in
  // it neither moves the window nor reaches the main view.
  ImGui::PushID(&subView);  // several views may share a window
  ImGui::InvisibleButton("##af-view", size,
                         ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                             ImGuiButtonFlags_MouseButtonMiddle);
  ImGui::PopID();
  ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);  // the wheel zooms instead of scrolling the window
  const bool hovered = ImGui::IsItemHovered();
  // (A view sees the modifier keys as they are: see drawFrame.)
  ImGuiIO& io = ImGui::GetIO();
  if (impl_->typingClick) io.KeyCtrl = false;
  subView.navigate(hovered);
  if (impl_->typingClick) io.KeyCtrl = true;

  // Draw it when ImGui renders this window, so that overlapping windows are
  // layered correctly; afterwards ImGui restores its own GL state.
  Impl::SubView& entry = impl_->subViews.emplace_back(Impl::SubView{this, &subView, background, std::move(draw)});
  ImDrawList* drawList = ImGui::GetWindowDrawList();
  drawList->AddCallback(&Impl::drawSubView, &entry);
  drawList->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
  return hovered;
}

void App::Impl::drawSubView(const ImDrawList*, const ImDrawCmd* command) {
  const auto& entry = *static_cast<const SubView*>(command->UserCallbackData);
  const Impl& s = *entry.app->impl_;
  Renderer& renderer = entry.app->renderer();
  renderer.setView(*entry.view, s.framebufferScale, s.framebufferHeight);
  renderer.clear(entry.background);
  if (entry.draw) entry.draw(renderer);
}

// --- Frame --------------------------------------------------------------------------

void App::Impl::drawFrame(App& app) {
  ImGuiIO& io = ImGui::GetIO();
  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplGlfw_NewFrame();
  ImGui::NewFrame();
  inFrame = true;
  // If a hook or a draw callback throws (a script command that draws a frame
  // reports that to its script), the frame is abandoned in a state from
  // which the next one can start: Dear ImGui's frame closed — it recovers
  // the windows left open — and nothing kept of the views reserved so far.
  struct Abandon {
    Impl& impl;
    bool rendered = false;  // ImGui::Render() has closed the frame
    ~Abandon() {
      if (!impl.inFrame) return;  // the frame was completed
      if (!rendered) {
        ImGuiIO& io = ImGui::GetIO();
        const bool asserts = std::exchange(io.ConfigErrorRecoveryEnableAssert, false);
        ImGui::EndFrame();
        io.ConfigErrorRecoveryEnableAssert = asserts;
      }
      impl.subViews.clear();
      impl.typingClick = false;
      impl.inFrame = false;
    }
  } abandon{*this};

  // The main view takes what the menu bar and the sidebar left over in the
  // previous frame (their sizes are only known once they have been built).
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  const float left = sidebarWasShown ? sidebarWidth : 0.0f;
  app.view.rect = {viewport->WorkPos.x + left, viewport->WorkPos.y,
                   std::max(viewport->WorkSize.x - left, 1.0f), std::max(viewport->WorkSize.y, 1.0f)};
  subViews.clear();
  sidebarShown = false;
  if (fitFrames > 0) {
    --fitFrames;
    app.view.fit(app.scene.bounds());
  }

  // A double-click on a slider opens it for typing the value.  Dear ImGui
  // does that on Ctrl+click (Cmd+click on macOS), which is hard to find and,
  // in a browser, not always the page's to have; so the second click of a
  // double-click over the interface is shown to the widgets as a Ctrl+click.
  // Other widgets make nothing of that, and the views get the real key.
  const bool ctrl = io.KeyCtrl;
  const ImGuiKeyChord mods = io.KeyMods;
  typingClick = io.MouseDoubleClicked[ImGuiMouseButton_Left] && io.WantCaptureMouse && !ctrl;
  if (typingClick) {
    io.KeyCtrl = true;
    io.KeyMods |= ImGuiMod_Ctrl;
  }
  app.gui();
  if (typingClick) {
    io.KeyCtrl = ctrl;
    io.KeyMods = mods;
    typingClick = false;
  }
  sidebarWasShown = sidebarShown;
  const Style& style = app.sceneStyle();

  // Mouse: editing first, the camera gets what editing does not use.
  const bool hovered = !io.WantCaptureMouse && app.view.rect.contains(io.MousePos.x, io.MousePos.y);
  const HandleEditor::Result edit = app.editor.update(app.scene, app.view, style, hovered);
  if (edit.modified)
    if (const auto object = app.editor.selectedObject()) app.onEdit(*object, app.editor.selectedHandle());
  app.view.navigate(hovered && !edit.captured);

  // Keyboard shortcuts, unless the user is typing into a widget.
  if (!io.WantTextInput) {
    for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key) {
      const bool isMouse = key >= ImGuiKey_MouseLeft && key <= ImGuiKey_MouseWheelY;
      if (!isMouse && ImGui::IsKeyPressed(ImGuiKey(key), false)) app.onKey(ImGuiKey(key));
    }
  }

  if (glfwGetTime() < statusUntil) {
    const ImVec2 at{app.view.rect.x + 10.0f, app.view.rect.y + app.view.rect.h - ImGui::GetFontSize() - 10.0f};
    ImGui::GetBackgroundDrawList()->AddText(at, IM_COL32(255, 255, 255, 230), statusText.c_str());
  }
  ImGui::Render();
  abandon.rendered = true;

  // Scene first, the interface on top of it.
  int width = 0, height = 0;
  glfwGetFramebufferSize(window, &width, &height);
  framebufferScale = io.DisplayFramebufferScale.x;
  framebufferHeight = height;
  glDisable(GL_SCISSOR_TEST);
  glViewport(0, 0, width, height);
  glClearColor(float(app.config.background.x()), float(app.config.background.y()),
               float(app.config.background.z()), 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  Renderer& renderer = app.renderer();
  renderer.setView(app.view, framebufferScale, framebufferHeight);
  app.scene.draw(renderer, app.view, style);
  app.editor.draw(renderer, app.view);
  app.draw(renderer);

  glDisable(GL_SCISSOR_TEST);
  glViewport(0, 0, width, height);
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
  ++app.frames_;
  inFrame = false;

  // Pictures asked for during the frame, now that it is complete.
  if (!captures.empty()) {
    std::string whole;  // read once for all who want the whole window
    for (const Capture& capture : std::exchange(captures, {})) {
      if (capture.region) {
        if (const std::string png = readPixels(capture.region); !png.empty()) capture.done(png);
      } else {
        if (whole.empty()) whole = readPixels();
        capture.done(whole);
      }
    }
  }
}

// The window's framebuffer as an encoded PNG image.  Must be called after a
// frame was drawn and before it is presented: afterwards the contents of the
// back buffer are undefined (and cleared, in a browser).
std::string App::Impl::readPixels(const std::optional<Rect>& region) const {
  int width = 0, height = 0;
  glfwGetFramebufferSize(window, &width, &height);
  if (width <= 0 || height <= 0) return {};  // minimised window, hidden frame
  // The part asked for, in framebuffer pixels; GL counts rows from the bottom.
  int x = 0, y = 0;
  if (region) {
    const double scale = framebufferScale;
    const int left = std::clamp(int(std::lround(region->x * scale)), 0, width);
    const int right = std::clamp(int(std::lround((region->x + region->w) * scale)), 0, width);
    const int top = std::clamp(int(std::lround(region->y * scale)), 0, height);
    const int bottom = std::clamp(int(std::lround((region->y + region->h) * scale)), 0, height);
    if (right <= left || bottom <= top) return {};
    x = left;
    y = height - bottom;
    width = right - left;
    height = bottom - top;
  }
  std::vector<unsigned char> pixels(std::size_t(width) * std::size_t(height) * 4);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

  // GL rows run bottom-up, PNG rows top-down: write with a negative stride.
  std::string png;
  const auto append = [](void* context, void* data, int size) {
    static_cast<std::string*>(context)->append(static_cast<const char*>(data), std::size_t(size));
  };
  stbi_write_png_to_func(append, &png, width, height, 4,
                         pixels.data() + std::size_t(width) * 4 * std::size_t(height - 1), -width * 4);
  return png;
}

// Show the frame just drawn.  A browser presents the canvas by itself when
// the frame callback returns.
static void present([[maybe_unused]] GLFWwindow* window) {
#if !defined(__EMSCRIPTEN__)
  glfwSwapBuffers(window);
#endif
}

void App::renderFrame() {
  if (impl_->inFrame) throw Error("renderFrame() / screenshot() called from a hook; use capture()");
  impl_->drawFrame(*this);
  present(impl_->window);
}

std::string App::screenshot() {
  if (impl_->inFrame) throw Error("renderFrame() / screenshot() called from a hook; use capture()");
  impl_->drawFrame(*this);
  std::string png = impl_->readPixels();
  present(impl_->window);
  return png;
}

void App::frame() {
  Impl& s = *impl_;
  const auto isActive = [&] {
    const double now = glfwGetTime();
    return s.redraw || now - s.lastActivity < kSettleSeconds || now >= s.wakeAt ||
           ImGui::GetIO().WantTextInput ||  // a text cursor blinks
           ImGui::IsAnyMouseDown();         // held buttons repeat, drags continue
  };
#if defined(__EMSCRIPTEN__)
  glfwPollEvents();
#else
  // Sleep until something happens instead of spinning.
  if (isActive()) glfwPollEvents();
  else glfwWaitEventsTimeout(0.25);
#endif
  // Hooks and callbacks must not throw (see app.hh); if one does all the
  // same, the frame is given up and the applet lives on to say so, instead
  // of ending with an exception nobody catches.
  const auto report = [&](const std::exception& e) {
    const std::string message = fill(tr("Internal error: %s"), {e.what()});
    if (message != s.statusText) std::fprintf(stderr, "%s\n", message.c_str());
    status(message);
  };
  // Work that the platform does a step at a time (the frames of a video);
  // its callbacks ask for a frame of ours.
  try {
    platform::poll();
  } catch (const std::exception& e) {
    report(e);
  }
  if (!isActive()) return;
  s.redraw = false;
  if (glfwGetTime() >= s.wakeAt) s.wakeAt = kNever;
  try {
    renderFrame();
  } catch (const std::exception& e) {
    report(e);
  }
}

int App::run(int argc, char** argv) {
  Impl& s = *impl_;
  theApp = this;
  platform::init(argc, argv);
  // The language asked for at start-up; the applet's own tables come in setup().
  if (const auto code = platform::option("lang"); code && !code->empty()) setLanguage(*code);

  glfwSetErrorCallback([](int, const char* description) { std::fprintf(stderr, "GLFW: %s\n", description); });
  if (!glfwInit()) {
    platform::fatal(tr("The window system could not be initialised."));
    return 1;
  }
#if defined(__EMSCRIPTEN__)
  const char* glslVersion = "#version 300 es";
  glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_ES_API);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
  emscripten::glfw3::SetNextWindowCanvasSelector("#canvas");
#else
  const char* glslVersion = "#version 330 core";
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);  // required on macOS
#endif
  glfwWindowHint(GLFW_SAMPLES, 4);  // antialiasing

  const float monitorScale = ImGui_ImplGlfw_GetContentScaleForMonitor(glfwGetPrimaryMonitor());
  s.window = glfwCreateWindow(int(config.width * monitorScale), int(config.height * monitorScale),
                              config.title.c_str(), nullptr, nullptr);
  if (!s.window) {
    platform::fatal(tr("This applet needs WebGL 2 (OpenGL 3.3 on the desktop), which is not available here."));
    glfwTerminate();
    return 1;
  }
  glfwMakeContextCurrent(s.window);
#if defined(__EMSCRIPTEN__)
  // The canvas follows the size of the browser window (the page embeds the
  // applet full-size; host pages embed that page in an iframe).
  emscripten::glfw3::MakeCanvasResizable(s.window, "window");
#else
  glfwSwapInterval(1);
  if (!gladLoadGL(glfwGetProcAddress)) return 1;
#endif

  // Any input wakes the render loop.  Installed before Dear ImGui's backend,
  // which chains to the callbacks it finds.
  static const auto wake = [] {
    if (theApp) theApp->impl_->lastActivity = glfwGetTime();
  };
  glfwSetKeyCallback(s.window, [](GLFWwindow*, int, int, int, int) { wake(); });
  glfwSetCharCallback(s.window, [](GLFWwindow*, unsigned) { wake(); });
  glfwSetMouseButtonCallback(s.window, [](GLFWwindow*, int, int, int) { wake(); });
  glfwSetCursorPosCallback(s.window, [](GLFWwindow*, double, double) { wake(); });
  glfwSetScrollCallback(s.window, [](GLFWwindow*, double, double) { wake(); });
  glfwSetCursorEnterCallback(s.window, [](GLFWwindow*, int) { wake(); });
  glfwSetWindowFocusCallback(s.window, [](GLFWwindow*, int) { wake(); });
  glfwSetWindowSizeCallback(s.window, [](GLFWwindow*, int, int) { wake(); });
  glfwSetFramebufferSizeCallback(s.window, [](GLFWwindow*, int, int) { wake(); });
  glfwSetWindowContentScaleCallback(s.window, [](GLFWwindow*, float, float) { wake(); });
#if !defined(__EMSCRIPTEN__)
  glfwSetWindowRefreshCallback(s.window, [](GLFWwindow*) { wake(); });
  glfwSetDropCallback(s.window, [](GLFWwindow*, int count, const char** paths) {
    for (int i = 0; i < count && theApp; ++i)
      platform::fetch(paths[i], theApp->impl_->deliver,
                      [](std::string error) { if (theApp) theApp->status(std::move(error)); });
  });
#endif

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;  // no layout file: applets start the same way every time
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  // Both fonts are scalable and embedded: crisp at any pixel density, and no
  // file to load.  Glyphs are rasterised when first used, so the size of
  // the text font's repertoire costs nothing.
  ImFontConfig textFont;
  textFont.FontDataOwnedByAtlas = false;  // the bytes are part of the program
  if (config.font == Config::Font::Compact) {
    io.Fonts->AddFontDefaultVector();
    // What the compact font lacks (ő, ű, Greek, arrows, ...) comes from the
    // text font instead of showing as "?".
    textFont.MergeMode = true;
  }
  io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(af_asset_text_font), int(af_asset_text_font_size), 0.0f,
                                 &textFont);
  ImGui::StyleColorsDark();
  ImGui::GetStyle().FontSizeBase = config.font == Config::Font::Compact ? kCompactFontSize : kTextFontSize;
  ImGui::GetStyle().ScaleAllSizes(monitorScale);
  ImGui::GetStyle().FontScaleDpi = monitorScale;
  ImGui_ImplGlfw_InitForOpenGL(s.window, true);
#if defined(__EMSCRIPTEN__)
  ImGui_ImplGlfw_InstallEmscriptenCallbacks(s.window, "#canvas");
#endif
  ImGui_ImplOpenGL3_Init(glslVersion);

  try {
    renderer_ = std::make_unique<Renderer>();
  } catch (const std::exception& e) {
    platform::fatal(fill(tr("The renderer could not be set up: %s"), {e.what()}));
    return 1;
  }
  // A first guess of the main view's rectangle, for code in setup() that
  // looks at it; the frame loop sets it properly.
  int windowWidth = 0, windowHeight = 0;
  glfwGetWindowSize(s.window, &windowWidth, &windowHeight);
  view.rect = {0.0f, 0.0f, float(std::max(windowWidth, 1)), float(std::max(windowHeight, 1))};
  s.sidebarOpen = !platform::option("embed").has_value();

  // Files arrive asynchronously; a failure to read one must not end the applet.
  s.deliver = [this](File file) {
    try {
      onFile(std::move(file));
    } catch (const std::exception& e) {
      status(e.what());
    }
  };
  platform::onDrop(s.deliver);
  platform::onActivity([this] { requestRedraw(); });
  registerCommands();

  setup();
  for (const std::string& location : platform::startupFiles())
    platform::fetch(location, s.deliver,
                    [this, location](std::string error) { status(fill(tr("Cannot load %s: %s"), {location, error})); });

#if !defined(__EMSCRIPTEN__)
  // `--screenshot=file.png`: draw the start-up state, save it and quit.  Used
  // by tests and for documentation images.
  if (const auto path = platform::option("screenshot")) {
    for (int i = 0; i < 3; ++i) renderFrame();  // let the interface layout settle
    return platform::saveFile(*path, screenshot()) ? 0 : 1;
  }
#endif

#if defined(__EMSCRIPTEN__)
  // The browser calls frame() once per display refresh; this call never returns.
  emscripten_set_main_loop_arg([](void* app) { static_cast<App*>(app)->frame(); }, this, 0, true);
#else
  while (!glfwWindowShouldClose(s.window)) frame();
#endif
  return 0;
}

}  // namespace af
