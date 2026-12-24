// Desktop implementation of af/platform.hh: options come from the command
// line, files from the file system, and the frames of videos from ffmpeg.
#include "platform_common.hh"

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <locale>
#include <sstream>
#include <utility>

#if !defined(_WIN32)
#  include <unistd.h>
#endif

namespace af::platform {
namespace {

std::vector<std::string> arguments;
std::string program = "applet";  // the name the program was started under, without directories and extension

std::optional<std::string> readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  std::ostringstream data;
  data << in.rdbuf();
  return std::move(data).str();
}

// Where remembered data is kept: a folder of this program in the user's
// configuration directory.  Empty if the environment names none.
std::filesystem::path memoryDirectory() {
  std::filesystem::path base;
  if (const char* config = std::getenv("XDG_CONFIG_HOME"); config && *config) base = config;
  else if (const char* appData = std::getenv("APPDATA"); appData && *appData) base = appData;
  else if (const char* home = std::getenv("HOME"); home && *home) base = std::filesystem::path(home) / ".config";
  else return {};
  return base / "applet-framework" / program;
}

// --- Videos ---------------------------------------------------------------------------
//
// ffmpeg is run as a program: once (ffprobe) for the length of the video,
// then once per frame, each run seeking to its time and writing one picture
// to a pipe.  A run takes a moment and is waited for — the one place where
// the desktop build blocks — so poll() makes one run per call and the applet
// draws in between.  The video is a temporary file meanwhile.
//
// On Windows there is none of this yet: the commands below are written for a
// POSIX shell.

#if !defined(_WIN32)

// Whether a program of that name is in one of the directories of PATH.
bool onPath(std::string_view name) {
  const char* path = std::getenv("PATH");
  if (!path) return false;
  const std::string_view directories = path;
  for (std::size_t from = 0; from <= directories.size();) {
    const std::size_t end = std::min(directories.find(':', from), directories.size());
    if (end > from) {
      const std::filesystem::path candidate = std::filesystem::path(directories.substr(from, end - from)) / name;
      std::error_code error;
      if (std::filesystem::is_regular_file(candidate, error) && access(candidate.c_str(), X_OK) == 0) return true;
    }
    from = end + 1;
  }
  return false;
}

// `text` as one word of a shell command, whatever is in it.
std::string shellWord(std::string_view text) {
  std::string word = "'";
  for (const char c : text) {
    if (c == '\'') word += "'\\''";
    else word += c;
  }
  return word + "'";
}

// Run a shell command and return what it wrote to its output; nothing if it
// could not be run or reported failure.  What it has to say about that goes
// to the terminal.
std::optional<std::string> run(const std::string& command) {
  std::FILE* pipe = popen(command.c_str(), "r");
  if (!pipe) return std::nullopt;
  std::string output;
  char buffer[65536];
  for (std::size_t count; (count = std::fread(buffer, 1, sizeof buffer, pipe)) > 0;) output.append(buffer, count);
  return pclose(pipe) == 0 ? std::optional(std::move(output)) : std::nullopt;
}

// A number as ffmpeg reads and writes it, whatever the locale of the program.
std::string plain(double number) {
  std::ostringstream text;
  text.imbue(std::locale::classic());
  text.setf(std::ios::fixed);
  text.precision(6);
  text << number;
  return text.str();
}
std::optional<double> number(const std::string& text) {
  std::istringstream in(text);
  in.imbue(std::locale::classic());
  double value = 0;
  if (in >> value && value >= 0) return value;
  return std::nullopt;
}

// The length of a video file in seconds, if ffprobe can tell.
std::optional<double> videoDuration(const std::filesystem::path& file) {
  const std::string probe = "ffprobe -v error -of csv=p=0 ";
  if (const auto output = run(probe + "-show_entries format=duration " + shellWord(file.string()))) {
    if (const auto duration = number(*output)) return duration;
    // A file that does not say (a recording of a browser, for one): the
    // time of its last packet of video.
    if (const auto times = run(probe + "-select_streams v:0 -show_entries packet=pts_time " + shellWord(file.string()))) {
      std::optional<double> last;
      std::istringstream lines(*times);
      for (std::string line; std::getline(lines, line);)
        if (const auto time = number(line); time && (!last || *time > *last)) last = time;
      return last;
    }
  }
  return std::nullopt;
}

// The frame of a video file that is shown at `time`, no side longer than
// `maxSize`; nothing if there is none.
std::optional<Image> videoFrame(const std::filesystem::path& file, double time, int maxSize) {
  // -ss before -i seeks, and is exact; the pictures come as BMP files, which
  // say their own size (ffmpeg has turned them upright by then).
  const std::string size = std::to_string(maxSize);
  const auto pictures = [&](double from, const std::string& howMany) {
    const auto output = run("ffmpeg -v error -nostdin -ss " + plain(from) + " -i " + shellWord(file.string()) + howMany +
                            " -an -sn -vf 'scale=w=min(iw\\," + size + "):h=min(ih\\," + size +
                            "):force_original_aspect_ratio=decrease' -c:v bmp -f image2pipe -");
    return output ? *output : std::string();
  };
  // The first frame from `time` on: the one shown then, or its successor.
  std::string bmp = pictures(time, " -frames:v 1");
  if (bmp.empty()) {
    // None begins after `time` — the last frame of the video is still on:
    // it is the last of those of the two seconds before.
    const double from = std::max(time - 2.0, 0.0);
    const std::string all = pictures(from, " -t " + plain(time - from));
    // One file after the other, each with its length in bytes 2 to 5.
    for (std::size_t at = 0; at + 6 <= all.size() && all[at] == 'B' && all[at + 1] == 'M';) {
      std::size_t length = 0;
      for (int i = 3; i >= 0; --i) length = length << 8 | static_cast<unsigned char>(all[at + 2 + std::size_t(i)]);
      if (length < 6 || length > all.size() - at) break;
      bmp = all.substr(at, length);
      at += length;
    }
  }
  if (bmp.empty()) return std::nullopt;
  try {
    return decodeImage(bmp);
  } catch (const Error&) {
    return std::nullopt;
  }
}

// A video being decoded, and its file, which goes when the work is done or
// the program ends.
struct VideoWork {
  detail::VideoJob job;
  std::string bytes;           // of the video, until they are in the file
  std::filesystem::path file;
  double duration = 0;
  int next = 0, delivered = 0;  // of the frames asked for

  VideoWork(detail::VideoJob job, std::string bytes) : job(std::move(job)), bytes(std::move(bytes)) {}
  VideoWork(VideoWork&& other) noexcept
      : job(std::move(other.job)), bytes(std::move(other.bytes)), file(std::exchange(other.file, {})),
        duration(other.duration), next(other.next), delivered(other.delivered) {}
  ~VideoWork() {
    std::error_code error;
    if (!file.empty()) std::filesystem::remove(file, error);
  }

  // Put the bytes into a file only this user can read, under a name nobody
  // can guess.  False if that cannot be done.
  bool write() {
    std::error_code error;
    std::string name = (std::filesystem::temp_directory_path(error) / "af-video-XXXXXX").string();
    if (error) return false;
    const int descriptor = mkstemp(name.data());
    if (descriptor < 0) return false;
    file = name;
    std::FILE* out = fdopen(descriptor, "wb");
    if (!out) {
      close(descriptor);
      return false;
    }
    const bool written = std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size();
    const bool closed = std::fclose(out) == 0;
    bytes = {};
    return written && closed;
  }
};
std::deque<VideoWork> videos;  // the first is the one at work

#endif

}  // namespace

void init(int argc, char** argv) {
  arguments.assign(argv + (argc > 0 ? 1 : 0), argv + argc);
  if (argc > 0 && argv[0]) {
    const std::string name = std::filesystem::path(argv[0]).stem().string();
    if (detail::validKey(name)) program = name;
  }
}

bool remember(std::string_view key, std::string_view data) {
  const std::filesystem::path directory = memoryDirectory();
  if (!detail::validKey(key) || directory.empty()) return false;
  std::error_code error;
  std::filesystem::create_directories(directory, error);
  if (error) return false;
  std::ofstream out(directory / std::string(key), std::ios::binary);
  out.write(data.data(), std::streamsize(data.size()));
  return bool(out);
}

std::optional<std::string> recall(std::string_view key) {
  const std::filesystem::path directory = memoryDirectory();
  if (!detail::validKey(key) || directory.empty()) return std::nullopt;
  return readFile((directory / std::string(key)).string());
}

void forget(std::string_view key) {
  const std::filesystem::path directory = memoryDirectory();
  if (!detail::validKey(key) || directory.empty()) return;
  std::error_code error;
  std::filesystem::remove(directory / std::string(key), error);
}

std::optional<std::string> option(std::string_view name) {
  const std::string flag = "--" + std::string(name);
  for (const std::string& a : arguments) {
    if (a == flag) return std::string();
    if (a.starts_with(flag + "=")) return a.substr(flag.size() + 1);
  }
  return std::nullopt;
}

std::vector<std::string> startupFiles() {
  std::vector<std::string> files;
  for (const std::string& a : arguments)
    if (!a.starts_with("--")) files.push_back(a);
  return files;
}

bool hasFileDialog() { return false; }

void openFile(std::string_view, std::function<void(File)>) {
  std::cerr << "No file dialog on the desktop build: drop a file onto the window, "
               "or pass it on the command line.\n";
}

void openFiles(std::string_view accept, std::function<void(File)> each) { openFile(accept, std::move(each)); }

bool saveFile(std::string_view name, std::string_view data) {
  std::ofstream out(std::string(name), std::ios::binary);
  out.write(data.data(), std::streamsize(data.size()));
  if (!out) std::cerr << "Cannot write " << name << "\n";
  return bool(out);
}

void fatal(std::string_view message) { std::cerr << message << "\n"; }

void fetch(std::string_view location, std::function<void(File)> done,
           std::function<void(std::string)> failed) {
  // Resolved immediately, but through the same path as the browser's
  // asynchronous replies so that callers see one behaviour.
  const int token = detail::state().add({std::move(done), std::move(failed)});
  if (auto data = readFile(std::string(location)))
    detail::state().resolve(token, {detail::baseName(location), std::move(*data)});
  else
    detail::state().reject(token, "cannot read " + std::string(location));
}

#if defined(_WIN32)

bool hasVideoDecoder() { return false; }

void decodeVideo(const File&, const VideoRequest&, std::function<void(VideoFrame)>, std::function<void(int, double)>,
                 std::function<void(std::string)> failed) {
  if (failed) failed("videos cannot be decoded in the Windows build");
  if (detail::state().activity) detail::state().activity();
}

void poll() {}

#else

bool hasVideoDecoder() {
  static const bool has = onPath("ffmpeg") && onPath("ffprobe");
  return has;
}

void decodeVideo(const File& video, const VideoRequest& request, std::function<void(VideoFrame)> frame,
                 std::function<void(int, double)> done, std::function<void(std::string)> failed) {
  videos.emplace_back(detail::VideoJob(request, std::move(frame), std::move(done), std::move(failed)), video.data);
}

void poll() {
  if (videos.empty()) return;
  // One step for the first video: its length, or a frame, or the end.  (The
  // callbacks may ask for further videos: those go to the back, and the
  // first stays where it is.)
  VideoWork& work = videos.front();
  const VideoRequest& request = work.job.request;
  std::optional<std::string> failure;
  bool finished = false;
  if (work.file.empty()) {
    if (!hasVideoDecoder()) failure = "videos need the programs ffmpeg and ffprobe, which are not installed";
    else if (!work.write()) failure = "the video could not be written to a temporary file";
    else if (const auto duration = videoDuration(work.file)) work.duration = *duration;
    else failure = "ffmpeg cannot read this video";
  } else if (work.next < request.frames) {
    // The same times as in the browser (platform_web.cc).
    const double end = request.end < 0 ? work.duration : std::min(request.end, work.duration);
    const double start = std::min(request.start, end);
    const double time = start + (work.next + 0.5) * (end - start) / request.frames;  // the middle of part `next`
    const int index = work.next++;  // counted first: a callback may throw
    if (auto image = videoFrame(work.file, time, request.maxSize)) {
      ++work.delivered;
      if (work.job.frame) work.job.frame({index, time, std::move(*image)});
    }
  } else if (work.delivered == 0 && request.frames > 0) {
    failure = "ffmpeg found no picture in this video";
  } else {
    finished = true;
  }
  if (failure || finished) {
    // Off the list first: a callback may throw.
    const VideoWork ended = std::move(videos.front());
    videos.pop_front();
    if (failure) {
      if (ended.job.failed) ended.job.failed(*failure);
    } else if (ended.job.done) {
      ended.job.done(ended.delivered, ended.duration);
    }
  }
  // Something happened, and more may be to come: the application takes
  // another turn.
  if (detail::state().activity) detail::state().activity();
}

#endif

void onDrop(std::function<void(File)> handler) { detail::state().drop = std::move(handler); }
void onActivity(std::function<void()> handler) { detail::state().activity = std::move(handler); }

}  // namespace af::platform
