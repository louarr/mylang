#include "lsp.hpp"
#include "diag.hpp"
#include "driver.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace fs = std::filesystem;

namespace {

// ---- Minimal self-contained JSON value/parser/serializer ----

struct JsonVal {
  enum class Kind { Null, Bool, Int, Double, String, Array, Object };
  Kind kind = Kind::Null;
  bool bval = false;
  int64_t ival = 0;
  double dval = 0.0;
  std::string sval;
  std::vector<JsonVal> arr;
  std::map<std::string, JsonVal> obj;

  static JsonVal make_null() { return JsonVal{}; }
  static JsonVal make_bool(bool b) {
    JsonVal v;
    v.kind = Kind::Bool;
    v.bval = b;
    return v;
  }
  static JsonVal make_int(int64_t n) {
    JsonVal v;
    v.kind = Kind::Int;
    v.ival = n;
    return v;
  }
  static JsonVal make_str(std::string s) {
    JsonVal v;
    v.kind = Kind::String;
    v.sval = std::move(s);
    return v;
  }
  static JsonVal make_arr() {
    JsonVal v;
    v.kind = Kind::Array;
    return v;
  }
  static JsonVal make_obj() {
    JsonVal v;
    v.kind = Kind::Object;
    return v;
  }

  const JsonVal* get(const std::string& k) const {
    if (kind != Kind::Object) return nullptr;
    auto it = obj.find(k);
    return it == obj.end() ? nullptr : &it->second;
  }
};

class JsonParser {
 public:
  explicit JsonParser(const std::string& s) : s_(s) {}

  bool parse(JsonVal& out) {
    skip_ws();
    if (!parse_value(out)) return false;
    skip_ws();
    return pos_ == s_.size();
  }

 private:
  const std::string& s_;
  size_t pos_ = 0;

  void skip_ws() {
    while (pos_ < s_.size() &&
           (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\r' || s_[pos_] == '\n')) {
      ++pos_;
    }
  }

  bool parse_value(JsonVal& out) {
    skip_ws();
    if (pos_ >= s_.size()) return false;
    char c = s_[pos_];
    if (c == '{') return parse_object(out);
    if (c == '[') return parse_array(out);
    if (c == '"') return parse_string_val(out);
    if (c == 't' && s_.compare(pos_, 4, "true") == 0) {
      pos_ += 4;
      out = JsonVal::make_bool(true);
      return true;
    }
    if (c == 'f' && s_.compare(pos_, 5, "false") == 0) {
      pos_ += 5;
      out = JsonVal::make_bool(false);
      return true;
    }
    if (c == 'n' && s_.compare(pos_, 4, "null") == 0) {
      pos_ += 4;
      out = JsonVal::make_null();
      return true;
    }
    if (c == '-' || (c >= '0' && c <= '9')) return parse_number(out);
    return false;
  }

  bool parse_string_raw(std::string& out) {
    if (pos_ >= s_.size() || s_[pos_] != '"') return false;
    ++pos_;
    out.clear();
    while (pos_ < s_.size()) {
      char c = s_[pos_++];
      if (c == '"') return true;
      if (c == '\\') {
        if (pos_ >= s_.size()) return false;
        char e = s_[pos_++];
        switch (e) {
          case '"': out.push_back('"'); break;
          case '\\': out.push_back('\\'); break;
          case '/': out.push_back('/'); break;
          case 'b': out.push_back('\b'); break;
          case 'f': out.push_back('\f'); break;
          case 'n': out.push_back('\n'); break;
          case 'r': out.push_back('\r'); break;
          case 't': out.push_back('\t'); break;
          case 'u': {
            if (pos_ + 4 > s_.size()) return false;
            unsigned code = 0;
            for (int i = 0; i < 4; ++i) {
              char h = s_[pos_++];
              code <<= 4;
              if (h >= '0' && h <= '9') code |= static_cast<unsigned>(h - '0');
              else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned>(h - 'a' + 10);
              else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned>(h - 'A' + 10);
              else return false;
            }
            if (code < 0x80) {
              out.push_back(static_cast<char>(code));
            } else if (code < 0x800) {
              out.push_back(static_cast<char>(0xC0 | (code >> 6)));
              out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            } else {
              out.push_back(static_cast<char>(0xE0 | (code >> 12)));
              out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
              out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            }
            break;
          }
          default: return false;
        }
      } else {
        out.push_back(c);
      }
    }
    return false;
  }

  bool parse_string_val(JsonVal& out) {
    std::string s;
    if (!parse_string_raw(s)) return false;
    out = JsonVal::make_str(std::move(s));
    return true;
  }

  bool parse_number(JsonVal& out) {
    size_t start = pos_;
    if (s_[pos_] == '-') ++pos_;
    while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    bool is_float = false;
    if (pos_ < s_.size() && s_[pos_] == '.') {
      is_float = true;
      ++pos_;
      while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    }
    if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
      is_float = true;
      ++pos_;
      if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
      while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    }
    std::string tok = s_.substr(start, pos_ - start);
    try {
      if (is_float) {
        out.kind = JsonVal::Kind::Double;
        out.dval = std::stod(tok);
      } else {
        out = JsonVal::make_int(std::stoll(tok));
      }
      return true;
    } catch (...) {
      return false;
    }
  }

  bool parse_array(JsonVal& out) {
    ++pos_;  // '['
    out = JsonVal::make_arr();
    skip_ws();
    if (pos_ < s_.size() && s_[pos_] == ']') {
      ++pos_;
      return true;
    }
    while (pos_ < s_.size()) {
      JsonVal elem;
      if (!parse_value(elem)) return false;
      out.arr.push_back(std::move(elem));
      skip_ws();
      if (pos_ < s_.size() && s_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (pos_ < s_.size() && s_[pos_] == ']') {
        ++pos_;
        return true;
      }
      return false;
    }
    return false;
  }

  bool parse_object(JsonVal& out) {
    ++pos_;  // '{'
    out = JsonVal::make_obj();
    skip_ws();
    if (pos_ < s_.size() && s_[pos_] == '}') {
      ++pos_;
      return true;
    }
    while (pos_ < s_.size()) {
      skip_ws();
      std::string key;
      if (!parse_string_raw(key)) return false;
      skip_ws();
      if (pos_ >= s_.size() || s_[pos_] != ':') return false;
      ++pos_;
      JsonVal val;
      if (!parse_value(val)) return false;
      out.obj[std::move(key)] = std::move(val);
      skip_ws();
      if (pos_ < s_.size() && s_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (pos_ < s_.size() && s_[pos_] == '}') {
        ++pos_;
        return true;
      }
      return false;
    }
    return false;
  }
};

static void json_escape(std::string& out, const std::string& s) {
  out.push_back('"');
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  out.push_back('"');
}

static void json_dump_into(std::string& out, const JsonVal& v) {
  switch (v.kind) {
    case JsonVal::Kind::Null:
      out += "null";
      break;
    case JsonVal::Kind::Bool:
      out += v.bval ? "true" : "false";
      break;
    case JsonVal::Kind::Int:
      out += std::to_string(v.ival);
      break;
    case JsonVal::Kind::Double: {
      std::ostringstream ss;
      ss << v.dval;
      out += ss.str();
      break;
    }
    case JsonVal::Kind::String:
      json_escape(out, v.sval);
      break;
    case JsonVal::Kind::Array:
      out.push_back('[');
      for (size_t i = 0; i < v.arr.size(); ++i) {
        if (i > 0) out.push_back(',');
        json_dump_into(out, v.arr[i]);
      }
      out.push_back(']');
      break;
    case JsonVal::Kind::Object: {
      out.push_back('{');
      bool first = true;
      for (const auto& [k, val] : v.obj) {
        if (!first) out.push_back(',');
        first = false;
        json_escape(out, k);
        out.push_back(':');
        json_dump_into(out, val);
      }
      out.push_back('}');
      break;
    }
  }
}

static std::string json_dump(const JsonVal& v) {
  std::string out;
  json_dump_into(out, v);
  return out;
}

// ---- URI <-> filesystem::path helpers ----

static int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static std::string percent_decode(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%' && i + 2 < s.size()) {
      int hi = hex_val(s[i + 1]);
      int lo = hex_val(s[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
    }
    out.push_back(s[i]);
  }
  return out;
}

static fs::path uri_to_path(const std::string& uri) {
  std::string s = uri;
  if (s.rfind("file:///", 0) == 0) {
    s = percent_decode(s.substr(7));  // keeps leading '/'
#ifdef _WIN32
    // "/C:/foo" -> "C:/foo"
    if (s.size() >= 3 && s[0] == '/' &&
        std::isalpha(static_cast<unsigned char>(s[1])) && s[2] == ':') {
      s = s.substr(1);
    }
#endif
  } else if (s.rfind("file://", 0) == 0) {
    s = percent_decode(s.substr(7));
  }
  return fs::path(s).lexically_normal();
}

static std::string norm_path_key(const fs::path& p) {
  std::error_code ec;
  fs::path canon = fs::weakly_canonical(p, ec);
  std::string s = (ec ? p : canon).lexically_normal().string();
#ifdef _WIN32
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
#endif
  return s;
}

// ---- JSON-RPC framing over stdio ----

static bool read_lsp_message(std::string& body_out) {
  size_t content_length = 0;
  bool have_len = false;
  std::string line;
  while (std::getline(std::cin, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) break;
    const std::string prefix = "Content-Length:";
    if (line.size() >= prefix.size()) {
      bool match = true;
      for (size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(line[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) {
          match = false;
          break;
        }
      }
      if (match) {
        std::string num = line.substr(prefix.size());
        size_t p = 0;
        while (p < num.size() && (num[p] == ' ' || num[p] == '\t')) ++p;
        try {
          content_length = static_cast<size_t>(std::stoull(num.substr(p)));
          have_len = true;
        } catch (...) {
          return false;
        }
      }
    }
  }
  if (!have_len) return false;
  body_out.assign(content_length, '\0');
  std::cin.read(body_out.data(), static_cast<std::streamsize>(content_length));
  return static_cast<size_t>(std::cin.gcount()) == content_length;
}

static void send_lsp_message(const JsonVal& msg) {
  std::string payload = json_dump(msg);
  std::cout << "Content-Length: " << payload.size() << "\r\n\r\n" << payload;
  std::cout.flush();
}

static void send_response(const JsonVal& id, JsonVal result) {
  JsonVal resp = JsonVal::make_obj();
  resp.obj["jsonrpc"] = JsonVal::make_str("2.0");
  resp.obj["id"] = id;
  resp.obj["result"] = std::move(result);
  send_lsp_message(resp);
}

static void send_error(const JsonVal& id, int code, const std::string& message) {
  JsonVal err = JsonVal::make_obj();
  err.obj["code"] = JsonVal::make_int(code);
  err.obj["message"] = JsonVal::make_str(message);
  JsonVal resp = JsonVal::make_obj();
  resp.obj["jsonrpc"] = JsonVal::make_str("2.0");
  resp.obj["id"] = id;
  resp.obj["error"] = std::move(err);
  send_lsp_message(resp);
}

static void send_notification(const std::string& method, JsonVal params) {
  JsonVal notif = JsonVal::make_obj();
  notif.obj["jsonrpc"] = JsonVal::make_str("2.0");
  notif.obj["method"] = JsonVal::make_str(method);
  notif.obj["params"] = std::move(params);
  send_lsp_message(notif);
}

static int compute_end_col(const std::string& text, int line0, int col0) {
  if (line0 < 0) return 1;
  int cur_line = 0;
  size_t line_start = 0;
  size_t n = text.size();
  while (cur_line < line0 && line_start < n) {
    if (text[line_start] == '\n') ++cur_line;
    ++line_start;
  }
  if (cur_line != line0) return col0 + 1;
  size_t line_end = line_start;
  while (line_end < n && text[line_end] != '\n' && text[line_end] != '\r') {
    ++line_end;
  }
  int line_len = static_cast<int>(line_end - line_start);
  if (col0 >= line_len) return line_len > 0 ? line_len : 1;

  auto is_ident = [](unsigned char c) {
    return std::isalnum(c) != 0 || c == '_';
  };
  int end_col = col0;
  unsigned char first = static_cast<unsigned char>(text[line_start + col0]);
  if (is_ident(first)) {
    while (end_col < line_len &&
           is_ident(static_cast<unsigned char>(text[line_start + end_col]))) {
      ++end_col;
    }
  } else {
    end_col = col0 + 1;
  }
  if (end_col <= col0) end_col = col0 + 1;
  return end_col;
}

static JsonVal make_diag(int line0, int col0, int end_col0, int severity,
                         const std::string& message) {
  JsonVal start = JsonVal::make_obj();
  start.obj["line"] = JsonVal::make_int(line0 < 0 ? 0 : line0);
  start.obj["character"] = JsonVal::make_int(col0 < 0 ? 0 : col0);

  JsonVal end = JsonVal::make_obj();
  end.obj["line"] = JsonVal::make_int(line0 < 0 ? 0 : line0);
  end.obj["character"] = JsonVal::make_int(end_col0 > col0 ? end_col0 : (col0 + 1));

  JsonVal range = JsonVal::make_obj();
  range.obj["start"] = std::move(start);
  range.obj["end"] = std::move(end);

  JsonVal d = JsonVal::make_obj();
  d.obj["range"] = std::move(range);
  d.obj["severity"] = JsonVal::make_int(severity);
  d.obj["source"] = JsonVal::make_str("mylang");
  d.obj["message"] = JsonVal::make_str(message);
  return d;
}

static void publish_diagnostics(const std::string& uri, JsonVal diags_arr) {
  JsonVal params = JsonVal::make_obj();
  params.obj["uri"] = JsonVal::make_str(uri);
  params.obj["diagnostics"] = std::move(diags_arr);
  send_notification("textDocument/publishDiagnostics", std::move(params));
}

static void analyze_and_publish(const std::string& uri, const fs::path& doc_path,
                                const std::string& text) {
  JsonVal diags = JsonVal::make_arr();
  try {
    check_program_lsp(doc_path);
  } catch (const diag::Error& e) {
    int line0 = e.line() > 0 ? e.line() - 1 : 0;
    int col0 = e.col() > 0 ? e.col() - 1 : 0;
    std::string msg = e.message();
    bool same_file = e.file().empty() ||
                     norm_path_key(e.file()) == norm_path_key(doc_path);
    if (same_file) {
      int end_col = 0;
      if (e.col() <= 0) {
        // Line-level error without column: underline the trimmed line content.
        int cur_line = 0;
        size_t ls = 0;
        while (cur_line < line0 && ls < text.size()) {
          if (text[ls] == '\n') ++cur_line;
          ++ls;
        }
        size_t le = ls;
        while (le < text.size() && text[le] != '\n' && text[le] != '\r') ++le;
        size_t trimmed_s = ls;
        while (trimmed_s < le && (text[trimmed_s] == ' ' || text[trimmed_s] == '\t')) ++trimmed_s;
        size_t trimmed_e = le;
        while (trimmed_e > trimmed_s && (text[trimmed_e - 1] == ' ' || text[trimmed_e - 1] == '\t')) --trimmed_e;
        col0 = static_cast<int>(trimmed_s - ls);
        end_col = static_cast<int>(trimmed_e - ls);
        if (end_col <= col0) end_col = col0 + 1;
      } else {
        end_col = compute_end_col(text, line0, col0);
      }
      diags.arr.push_back(make_diag(line0, col0, end_col, 1, msg));
    } else {
      std::string fname = e.file().filename().string();
      std::string prefix = "[" + fname;
      if (e.line() > 0) {
        prefix += ":" + std::to_string(e.line());
        if (e.col() > 0) prefix += ":" + std::to_string(e.col());
      }
      prefix += "] ";
      diags.arr.push_back(make_diag(0, 0, 1, 1, prefix + msg));
    }
  } catch (const std::exception& e) {
    diags.arr.push_back(make_diag(0, 0, 1, 1, e.what()));
  }
  publish_diagnostics(uri, std::move(diags));
}

}  // namespace

int run_lsp_server() {
#ifdef _WIN32
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  std::ios::sync_with_stdio(false);
  std::cin.tie(nullptr);

  bool shutdown_requested = false;
  std::unordered_map<std::string, std::string> open_docs;  // uri -> text

  std::string raw;
  while (read_lsp_message(raw)) {
    JsonVal msg;
    JsonParser parser(raw);
    if (!parser.parse(msg) || msg.kind != JsonVal::Kind::Object) continue;

    const JsonVal* method_v = msg.get("method");
    const JsonVal* id_v = msg.get("id");
    const JsonVal* params_v = msg.get("params");
    std::string method = (method_v && method_v->kind == JsonVal::Kind::String)
                             ? method_v->sval
                             : "";

    if (method == "initialize") {
      JsonVal caps = JsonVal::make_obj();
      caps.obj["textDocumentSync"] = JsonVal::make_int(1);  // Full sync
      JsonVal info = JsonVal::make_obj();
      info.obj["name"] = JsonVal::make_str("mylang-lsp");
      info.obj["version"] = JsonVal::make_str("0.1.0");
      JsonVal res = JsonVal::make_obj();
      res.obj["capabilities"] = std::move(caps);
      res.obj["serverInfo"] = std::move(info);
      if (id_v) send_response(*id_v, std::move(res));
    } else if (method == "initialized") {
      // No-op notification.
    } else if (method == "shutdown") {
      shutdown_requested = true;
      if (id_v) send_response(*id_v, JsonVal::make_null());
    } else if (method == "exit") {
      break;
    } else if (method == "textDocument/didOpen") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      const JsonVal* text_v = td ? td->get("text") : nullptr;
      if (uri_v && uri_v->kind == JsonVal::Kind::String && text_v &&
          text_v->kind == JsonVal::Kind::String) {
        fs::path p = uri_to_path(uri_v->sval);
        open_docs[uri_v->sval] = text_v->sval;
        set_source_overlay(p, text_v->sval);
        analyze_and_publish(uri_v->sval, p, text_v->sval);
      }
    } else if (method == "textDocument/didChange") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      const JsonVal* changes_v = params_v ? params_v->get("contentChanges") : nullptr;
      if (uri_v && uri_v->kind == JsonVal::Kind::String && changes_v &&
          changes_v->kind == JsonVal::Kind::Array && !changes_v->arr.empty()) {
        const JsonVal& last = changes_v->arr.back();
        const JsonVal* text_v = last.get("text");
        if (text_v && text_v->kind == JsonVal::Kind::String) {
          fs::path p = uri_to_path(uri_v->sval);
          open_docs[uri_v->sval] = text_v->sval;
          set_source_overlay(p, text_v->sval);
          analyze_and_publish(uri_v->sval, p, text_v->sval);
        }
      }
    } else if (method == "textDocument/didSave") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      if (uri_v && uri_v->kind == JsonVal::Kind::String) {
        const JsonVal* text_v = params_v ? params_v->get("text") : nullptr;
        fs::path p = uri_to_path(uri_v->sval);
        if (text_v && text_v->kind == JsonVal::Kind::String) {
          open_docs[uri_v->sval] = text_v->sval;
          set_source_overlay(p, text_v->sval);
        }
        auto it = open_docs.find(uri_v->sval);
        if (it != open_docs.end()) {
          analyze_and_publish(uri_v->sval, p, it->second);
        }
      }
    } else if (method == "textDocument/didClose") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      if (uri_v && uri_v->kind == JsonVal::Kind::String) {
        fs::path p = uri_to_path(uri_v->sval);
        open_docs.erase(uri_v->sval);
        clear_source_overlay(p);
        publish_diagnostics(uri_v->sval, JsonVal::make_arr());
      }
    } else if (id_v) {
      send_error(*id_v, -32601, "Method not found: " + method);
    }
  }

  clear_all_source_overlays();
  return shutdown_requested ? 0 : 1;
}
