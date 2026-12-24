// media — pictures and videos in an applet, and an interface in two languages.
//
// Drop image files or a video onto it (in the browser there is also a button
// that opens them): each picture, and each of a few frames of the video,
// becomes a texture, and the one chosen in the list fills the view.  The
// texts are English or Hungarian: try ?lang=hu (--lang=hu on the desktop).
#include <af/af.hh>

#include <algorithm>
#include <cstdio>

namespace {

// The texts of this applet in Hungarian; the framework has its own.
constexpr std::pair<const char*, const char*> kHungarian[] = {
    {"Media", "Média"},
    {"Language", "Nyelv"},
    {"Drop pictures or a video onto the applet.", "Húzzon képeket vagy egy videót az appletre."},
    {"Open files...", "Fájlok megnyitása..."},
    {"Frames of a video", "Képkockák videónként"},
    {"Clear", "Törlés"},
    {"Decoding the video...", "A videó dekódolása..."},
    {"Videos cannot be decoded here.", "Itt nem lehet videót dekódolni."},
};

bool isVideo(const std::string& name) {
  const std::string extension = af::formatOf(name);  // lower case, without the dot
  return extension == "mp4" || extension == "webm" || extension == "mov" || extension == "m4v";
}

}  // namespace

class Media : public af::App {
  struct Picture {
    std::string name;
    af::Image image;      // kept for the script command "media.get"
    af::Texture texture;  // what is drawn
  };
  std::vector<Picture> pictures_;
  std::size_t shown_ = 0;
  int frames_ = 8;     // taken of a video
  int decoding_ = 0;   // videos at work

public:
  // Hungarian needs letters that the compact font has to borrow: the text font has them all.
  Media() { config.font = Config::Font::Text; }

private:
  void add(std::string name, af::Image image) {
    af::Texture texture(image.width, image.height, image.rgba.data());
    pictures_.push_back({std::move(name), std::move(image), std::move(texture)});
    shown_ = pictures_.size() - 1;
  }

  // A picture is decoded on the spot (decodeImage() throws for a file that is
  // none, and the framework shows the message); the frames of a video arrive
  // one by one over the following frames of the applet.
  void onFile(af::File file) override {
    if (!isVideo(file.name)) {
      add(file.name, af::decodeImage(file.data));
      return;
    }
    if (!af::platform::hasVideoDecoder()) throw af::Error(af::tr("Videos cannot be decoded here."));
    af::VideoRequest request;
    request.frames = frames_;
    ++decoding_;
    af::platform::decodeVideo(
        file, request,
        [this, name = file.name](af::VideoFrame frame) {
          char time[32];
          std::snprintf(time, sizeof time, " @ %.2f s", frame.time);
          add(name + time, std::move(frame.image));
        },
        [this](int, double) { --decoding_; },
        [this](std::string error) {
          --decoding_;
          status(std::move(error));
        });
  }

  void setup() override {
    af::addTranslations("hu", kHungarian);

    af::commands().add("media.list", R"(List the pictures the applet holds.
Returns:
  pictures: a list with, for each picture, name: string and width, height: integers - in pixels
  decoding: true or false - whether frames of a video are still to come)",
        [this](const af::Json&, const af::Arrays&) {
          af::Reply reply;
          reply.result["pictures"] = af::Json::array();
          for (const Picture& picture : pictures_)
            reply.result["pictures"].push_back(
                {{"name", picture.name}, {"width", picture.image.width}, {"height", picture.image.height}});
          reply.result["decoding"] = decoding_ > 0;
          return reply;
        });
    af::commands().add("media.get", R"(Get the pixels of a picture.
Arguments:
  index: integer - which one, counted from 0 as in media.list
Returns arrays:
  rgba: H x W x 4 bytes - red, green, blue and alpha of each pixel, rows from the top
Example: {"index": 0})",
        [this](const af::Json& args, const af::Arrays&) {
          const std::size_t index = args.at("index").get<std::size_t>();
          if (index >= pictures_.size()) throw af::Error("there is no such picture");
          const af::Image& image = pictures_[index].image;
          af::Reply reply;
          reply.arrays.add<std::uint8_t>("rgba", image.rgba, {std::size_t(image.height), std::size_t(image.width), 4});
          return reply;
        });
  }

  void gui() override {
    // (Chosen in the combo box below, applied here: the labels of a frame
    // are all in one language.)
    if (!nextLanguage_.empty()) af::setLanguage(std::exchange(nextLanguage_, {}));

    if (beginSidebar(af::trId("Media"))) {
      if (ImGui::BeginCombo(af::trId("Language"), af::language().c_str())) {
        for (const std::string& code : af::languages())
          if (ImGui::Selectable(code.c_str(), code == af::language())) nextLanguage_ = code;
        ImGui::EndCombo();
      }
      ImGui::TextWrapped("%s", af::tr("Drop pictures or a video onto the applet."));
      if (af::platform::hasFileDialog() && ImGui::Button(af::trId("Open files...")))
        af::platform::openFiles(".png,.jpg,.jpeg,.bmp,.gif,.tga,.mp4,.webm,.mov,.m4v", [this](af::File file) {
          // (No hook: what onFile() throws is ours to report.)
          try {
            onFile(std::move(file));
          } catch (const std::exception& error) {
            status(error.what());
          }
        });
      ImGui::SliderInt(af::trId("Frames of a video"), &frames_, 1, 30, "%d", ImGuiSliderFlags_AlwaysClamp);
      if (ImGui::Button(af::trId("Clear"))) pictures_.clear();
      if (decoding_ > 0) ImGui::TextUnformatted(af::tr("Decoding the video..."));
      ImGui::Separator();
      for (std::size_t i = 0; i < pictures_.size(); ++i) {
        ImGui::PushID(int(i));
        if (ImGui::Selectable(pictures_[i].name.c_str(), i == shown_)) shown_ = i;
        ImGui::PopID();
      }
      endSidebar();
    }

    // The picture chosen, as large as the view allows.
    if (shown_ < pictures_.size()) {
      const af::Texture& texture = pictures_[shown_].texture;
      const float scale = std::min(view.rect.w / float(texture.width()), view.rect.h / float(texture.height()));
      const ImVec2 size(scale * float(texture.width()), scale * float(texture.height()));
      const ImVec2 corner(view.rect.x + 0.5f * (view.rect.w - size.x), view.rect.y + 0.5f * (view.rect.h - size.y));
      ImGui::GetBackgroundDrawList()->AddImage(ImTextureID(texture.id()), corner, {corner.x + size.x, corner.y + size.y});
    }
  }

  std::string nextLanguage_;
};

AF_MAIN(Media)
