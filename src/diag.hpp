#pragma once
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace diag {

inline std::filesystem::path g_file;
inline std::vector<std::string> g_lines;

inline void set_source(const std::filesystem::path& file,
                       const std::string& text) {
  g_file = file;
  g_lines.clear();
  std::string line;
  for (char c : text) {
    if (c == '\n') {
      g_lines.push_back(line);
      line.clear();
    } else if (c != '\r')
      line.push_back(c);
  }
  g_lines.push_back(line);
}

class Error : public std::runtime_error {
 public:
  Error(int line, int col, const std::string& msg)
      : std::runtime_error(format(line, col, msg)), line_(line), col_(col),
        message_(msg) {}
  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] int col() const { return col_; }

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
};

[[noreturn]] inline void fail(int line, int col, const std::string& msg) {
  throw Error(line, col, msg);
}

}  // namespace diag