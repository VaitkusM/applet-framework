// Platform services that differ between the browser and the desktop:
// start-up options, opening / saving / fetching files, decoding videos.
//
// In the browser there is no file system and all of these are asynchronous,
// so the interface is callback-based on both platforms.  Callbacks run on the
// main thread, between frames.
#pragma once

#include <af/image.hh>

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace af {

// A file held in memory.
struct File {
  std::string name;  // file name without directories, e.g. "bunny.obj"
  std::string data;  // the raw bytes
};

// Frames of a video, decoded by what the platform has: the browser's own
// decoder (a <video> element) in the browser, the programs `ffmpeg` and
// `ffprobe` on the desktop, if they are installed (not on Windows).  Which
// formats can be read depends on that: MP4 / H.264 and WebM nearly everywhere.
struct VideoRequest {
  int frames = 30;     // how many: one from the middle of each of so many equal parts of [start, end]
  int maxSize = 512;   // the longer side of a frame, in pixels; a larger video is scaled down, none is scaled up
  double start = 0.0;  // seconds from the beginning of the video
  double end = -1.0;   // seconds; negative, or beyond the end: the end of the video
};
struct VideoFrame {
  int index = 0;      // which of the frames asked for, from 0
  double time = 0.0;  // where in the video it is, in seconds
  Image image;        // upright, whichever way the camera was held
};

namespace platform {

// Record the command line (desktop).  Called by App::run().
void init(int argc, char** argv);

// A start-up option: the URL query parameter `?name=value` in the browser,
// the argument `--name=value` (or `--name`, giving "") on the desktop.
std::optional<std::string> option(std::string_view name);

// Files to load at start-up: every `file` URL parameter in the browser
// (URLs relative to the page), the positional arguments on the desktop.
std::vector<std::string> startupFiles();

// Whether openFile() can show a file dialog (browser: yes, desktop: no —
// there, files are dropped onto the window or given on the command line).
bool hasFileDialog();

// Let the user choose a file.  `accept` lists the offered extensions, e.g.
// ".obj,.ply,.stl".  `done` is called if a file was chosen and read.
void openFile(std::string_view accept, std::function<void(File)> done);

// The same for several files: the dialog lets the user choose more than one,
// and `each` is called once per file chosen, in the order of the dialog's
// list, as each has been read.
void openFiles(std::string_view accept, std::function<void(File)> each);

// Hand a file to the user: a download in the browser, a file in the current
// directory on the desktop.  Returns false if it could not be written.
bool saveFile(std::string_view name, std::string_view data);

// Report an error that the applet cannot recover from: shown over the page
// in the browser, printed on the desktop.
void fatal(std::string_view message);

// Load a URL (browser) or a path (desktop).
void fetch(std::string_view location, std::function<void(File)> done,
           std::function<void(std::string error)> failed);

// Read a file shipped with the applet: `path` is relative to the DATA directory
// given to af_add_applet(), e.g. readData(AF_DATA_DIR, "bunny.obj").  In the
// browser the directory is packaged with the applet and mounted in memory, so
// this is synchronous on both platforms.  Returns nothing if there is no such file.
std::optional<File> readData(std::string_view dataDir, std::string_view path);

// A few small pieces of data that outlive the session — a list of recent
// files, say; not a place for documents.  In the browser they are kept in the
// page's localStorage (per site and page, a few megabytes in all, and not at
// all where the browser refuses, e.g. in some embedded or private contexts);
// on the desktop in files under the user's configuration directory
// ($XDG_CONFIG_HOME or ~/.config, %APPDATA% on Windows), in a folder named
// after the program.  `key` is 1 to 64 characters out of A-Z a-z 0-9 . _ -;
// `data` may be any bytes.
//
// remember() returns false if the data could not be kept (no storage, no
// room, an invalid key); recall() returns nothing if there is no such data;
// forget() removes it.  None of them throws.
bool remember(std::string_view key, std::string_view data);
std::optional<std::string> recall(std::string_view key);
void forget(std::string_view key);

// Whether decodeVideo() can work here at all (desktop: whether the two
// programs are on the PATH, looked up once).
bool hasVideoDecoder();

// Decode frames of `video` (the bytes of a video file).  `frame` is called
// once per frame, in order, each as soon as it is there — a frame at a time,
// between the frames the applet draws, so the applet goes on running and can
// show what has arrived.  Then `done` is called with the number of frames
// delivered and the length of the video in seconds; or, if the video cannot
// be read, `failed` with the reason, at whatever point that turns out.
// (Fewer frames than asked for are delivered if the video has none at some
// of the times.)  Several requests may be under way at once; each gets its
// own frames in order.
void decodeVideo(const File& video, const VideoRequest& request, std::function<void(VideoFrame)> frame,
                 std::function<void(int frames, double duration)> done,
                 std::function<void(std::string error)> failed);

// Take the next step of the work in hand (desktop: one frame of a video; a
// browser works by itself).  Called by App once per turn of its loop; a
// program without an App calls it until its callbacks have run.
void poll();

// Called with every file dropped onto the window / canvas.
void onDrop(std::function<void(File)> handler);

// Called after any of the asynchronous callbacks above has run, so that the
// application can redraw.
void onActivity(std::function<void()> handler);

}  // namespace platform
}  // namespace af
