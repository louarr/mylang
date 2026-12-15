#pragma once
#include <filesystem>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace diag {

inline std::filesystem::path g_file;
inline std::vector<std::string> g_lines;
inline std::unordered_map<std::string, std::vector<std::string>> g_sources;

inline void set_source(const std::filesystem::path& file,
                       const std::string& text) {
  g_file = file;
  std::vector<std::string> lines;
  std::string line;
  for (char c : text) {
    if (c == '\n') {
      lines.push_back(line);
      line.clear();
    } else if (c != '\r')
      line.push_back(c);
  }
  lines.push_back(line);
  g_sources[file.string()] = lines;
  g_lines = std::move(lines);
}

inline void switch_source(const std::filesystem::path& file) {
  if (file.empty()) return;
  g_file = file;
  auto it = g_sources.find(file.string());
  if (it != g_sources.end())
    g_lines = it->second;
  else
    g_lines.clear();
}

class Error : public std::runtime_error {
 public:
  Error(int line, int col, const std::string& msg)
      : std::runtime_error(format(line, col, msg)), line_(line), col_(col),
        message_(msg), file_(g_file) {}
  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] int col() const { return col_; }
  [[nodiscard]] const std::string& message() const { return message_; }
  [[nodiscard]] const std::filesystem::path& file() const { return file_; }

  static std::string format(int line, int col, const std::string& msg) {
    std::string out;
    if (!g_file.empty()) out += g_file.string() + ": ";
    if (line > 0) out += std::to_string(line) + ":" + std::to_string(col) + ": ";
    out += "error: " + msg;
    if (line > 0 && line <= (int)g_lines.size()) {
      out += "\n  " + g_lines[line - 1];
      out += "\n  ";
      int caret = col > 0 ? col - 1 : 0;
      for (int i = 0; i < caret && i < 200; ++i) {
        char ch = g_lines[line - 1][i];
        out += (ch == '\t') ? '\t' : ' ';
      }
      out += "^";
    }
    return out;
  }

 private:
  int line_;
  int col_;
  std::string message_;
  std::filesystem::path file_;
};

[[noreturn]] inline void fail(int line, int col, const std::string& msg) {
  throw Error(line, col, msg);
}

}  // namespace diag