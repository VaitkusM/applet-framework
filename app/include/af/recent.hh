// RecentFiles — the files opened lately, for a "Recent" menu.
//
// A page in a browser is given the contents of a file, never a path to open
// it by again, so the list keeps the contents — in memory for the session,
// and through platform::remember() beyond it (the browser's storage for
// the page, a configuration folder on the desktop).  That storage is small:
// a file above kMaxStoredFile bytes, or one that no longer fits into
// kMaxStoredTotal with the files opened after it, stays in the list for the
// session only.  A file the applet ships (a sample) is remembered by its
// name alone.
//
//   af::RecentFiles recent;
//   recent.restore();                      // in setup()
//   recent.add(file, false);               // after a file was opened
//   for (const auto& entry : recent.entries()) ...   // the menu
//   recent.remove(index);                  // one entry off the list
//
// The list is one per applet (keys "recent" and "recent.<n>" of remember()).
#pragma once

#include <af/platform.hh>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace af {

class RecentFiles {
public:
  struct Entry {
    std::string name;
    bool sample = false;  // a bundled sample: `data` is empty, the applet has it
    std::string data;     // the bytes of the file
  };

  static constexpr std::size_t kMaxEntries = 20;
  static constexpr std::size_t kMaxStoredFile = 512 * 1024, kMaxStoredTotal = 1536 * 1024;

  // Most recent first.
  const std::vector<Entry>& entries() const { return entries_; }

  // Read the list kept from earlier sessions.  Once, at start-up.
  void restore() {
    entries_.clear();
    const std::optional<std::string> index = platform::recall(kIndexKey);
    if (!index) return;
    // One line per entry: "S <name>" for a sample, "F <slot> <name>" for a
    // file whose bytes are under key recent.<slot>.
    std::size_t from = 0;
    while (from < index->size() && entries_.size() < kMaxEntries) {
      const std::size_t end = std::min(index->find('\n', from), index->size());
      const std::string line = index->substr(from, end - from);
      from = end + 1;
      if (line.size() > 2 && line[0] == 'S' && line[1] == ' ') {
        entries_.push_back({line.substr(2), true, {}});
      } else if (line.size() > 4 && line[0] == 'F' && line[1] == ' ') {
        // The slot: one or two digits, then a blank.
        std::size_t at = 2, slot = 0;
        while (at < line.size() && at < 4 && line[at] >= '0' && line[at] <= '9') slot = 10 * slot + std::size_t(line[at++] - '0');
        if (at == 2 || at + 1 >= line.size() || line[at] != ' ' || slot >= kMaxEntries) continue;
        if (auto data = platform::recall(dataKey(slot)))
          entries_.push_back({line.substr(at + 1), false, std::move(*data)});
      }
    }
  }

  // `file` was opened (`sample`: it is the bundled sample of that name): it
  // is the most recent one now.
  void add(const File& file, bool sample) {
    std::erase_if(entries_, [&](const Entry& e) { return e.name == file.name && e.sample == sample; });
    entries_.insert(entries_.begin(), Entry{file.name, sample, sample ? std::string() : file.data});
    if (entries_.size() > kMaxEntries) entries_.resize(kMaxEntries);
    store();
  }

  // Take entry `index` (of entries()) off the list, and its bytes out of the
  // storage.  Nothing happens if there is no such entry.
  void remove(std::size_t index) {
    if (index >= entries_.size()) return;
    entries_.erase(entries_.begin() + std::ptrdiff_t(index));
    store();
  }

  void clear() {
    entries_.clear();
    store();
  }

private:
  static constexpr const char* kIndexKey = "recent";
  static std::string dataKey(std::size_t slot) { return "recent." + std::to_string(slot); }

  // Write the list to the storage as far as it fits (see the top of the
  // file); what was there before is replaced.
  void store() const {
    std::string index;
    std::size_t slot = 0, total = 0;
    for (const Entry& entry : entries_) {
      // A name is one line of the index.
      std::string name = entry.name;
      std::replace(name.begin(), name.end(), '\n', ' ');
      if (entry.sample) {
        index += "S " + name + "\n";
      } else if (entry.data.size() <= kMaxStoredFile && total + entry.data.size() <= kMaxStoredTotal &&
                 platform::remember(dataKey(slot), entry.data)) {
        index += "F " + std::to_string(slot) + " " + name + "\n";
        total += entry.data.size();
        ++slot;
      }
    }
    for (; slot < kMaxEntries; ++slot) platform::forget(dataKey(slot));
    platform::remember(kIndexKey, index);
  }

  std::vector<Entry> entries_;
};

}  // namespace af
