#include "lsp.hpp"
#include "ast.hpp"
#include "diag.hpp"
#include "driver.hpp"
#include "monomorph.hpp"
#include "parser.hpp"
#include "types.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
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

static std::string path_to_uri(const fs::path& p) {
  std::error_code ec;
  fs::path canon = fs::weakly_canonical(p, ec);
  std::string s = (ec ? p : canon).generic_string();
  std::string enc;
  enc.reserve(s.size() + 16);
  for (unsigned char c : s) {
    if (c == ' ') enc += "%20";
    else if (c == '%') enc += "%25";
    else enc.push_back(static_cast<char>(c));
  }
  if (!enc.empty() && enc[0] == '/') return "file://" + enc;
  return "file:///" + enc;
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

struct SavedDiag {
  int line0 = 0;
  int start_col = 0;
  int end_col = 1;
  int severity = 1;
  std::string message;
};

struct LspDoc {
  std::string uri;
  fs::path path;
  std::string text;
  std::unique_ptr<Program> ast;
  std::unique_ptr<TypedProgram> typed;
  LoadedImportInfo import_info;
  std::vector<SavedDiag> last_diags;
};

static bool is_visible_in_doc(const LspDoc& doc, bool is_private,
                              const std::string& source_file) {
  if (!is_private) return true;
  if (source_file.empty()) return true;
  return norm_path_key(source_file) == norm_path_key(doc.path);
}

static std::string resolve_module_prefix(const LspDoc& doc, const std::string& qual) {
  auto it = doc.import_info.mod_aliases.find(qual);
  if (it != doc.import_info.mod_aliases.end()) return it->second;
  return qual;
}

static std::string resolve_qualified_sym(const LspDoc& doc, const std::string& qual,
                                         const std::string& word) {
  auto mit = doc.import_info.mod_member_rewrites.find(qual);
  if (mit != doc.import_info.mod_member_rewrites.end()) {
    auto sit = mit->second.find(word);
    if (sit != mit->second.end()) {
      if (sit->second.first.empty()) return sit->second.second;
      return sit->second.first + "." + sit->second.second;
    }
  }
  return resolve_module_prefix(doc, qual) + "." + word;
}

static std::string resolve_unqualified_sym(const LspDoc& doc, const std::string& word) {
  auto sit = doc.import_info.selective.find(word);
  if (sit != doc.import_info.selective.end()) {
    if (sit->second.first.empty()) return sit->second.second;
    return sit->second.first + "." + sit->second.second;
  }
  return word;
}

static std::string format_type_ann(const TypeAnn* t) {
  if (!t) return "void";
  if (t->is_func) {
    std::string out = "fn(";
    for (size_t i = 0; i < t->fn_params.size(); ++i) {
      if (i > 0) out += ", ";
      out += format_type_ann(t->fn_params[i].get());
    }
    out += ") -> ";
    out += t->fn_ret ? format_type_ann(t->fn_ret.get()) : "void";
    return out;
  }
  if (t->key && t->val) {
    return "{" + format_type_ann(t->key.get()) + ": " + format_type_ann(t->val.get()) + "}";
  }
  if (t->elem) {
    return "[" + format_type_ann(t->elem.get()) + "]";
  }
  std::string out = t->name.empty() ? "any" : t->name;
  if (!t->type_args.empty()) {
    out += "[";
    for (size_t i = 0; i < t->type_args.size(); ++i) {
      if (i > 0) out += ", ";
      out += format_type_ann(t->type_args[i].get());
    }
    out += "]";
  }
  return out;
}

static std::string short_sym_name(const std::string& full) {
  auto dot = full.rfind('.');
  if (dot == std::string::npos) return full;
  return full.substr(dot + 1);
}

static std::string format_func_sig(const FunctionDef& f, const TypePtr& resolved_type) {
  std::string out = f.is_private ? "private " : "";
  out += f.is_extern ? "extern def " : "def ";
  if (!f.recv_type.empty()) {
    out += f.recv_type + "." + short_sym_name(f.name);
  } else {
    out += f.name;
  }
  if (!f.type_params.empty()) {
    out += "[";
    for (size_t i = 0; i < f.type_params.size(); ++i) {
      if (i > 0) out += ", ";
      out += f.type_params[i];
    }
    out += "]";
  }
  out += "(";
  for (size_t i = 0; i < f.params.size(); ++i) {
    if (i > 0) out += ", ";
    if (f.params[i].is_mut) out += "mut ";
    out += f.params[i].name;
    if (f.params[i].ann) {
      out += ": " + format_type_ann(f.params[i].ann.get());
    } else if (resolved_type && resolved_type->kind == TypeKind::Func &&
               i < resolved_type->params.size() && resolved_type->params[i]) {
      out += ": " + type_str(resolved_type->params[i]);
    }
  }
  if (f.is_variadic) {
    if (!f.params.empty()) out += ", ";
    out += "...";
  }
  out += ") -> ";
  if (f.ret_ann) {
    out += format_type_ann(f.ret_ann.get());
  } else if (resolved_type && resolved_type->kind == TypeKind::Func && resolved_type->ret) {
    out += type_str(resolved_type->ret);
  } else {
    out += "void";
  }
  return out;
}

static std::string format_struct_hover(const StructDef& s) {
  std::string out = std::string(s.is_private ? "private " : "") + "struct " + s.name;
  if (!s.type_params.empty()) {
    out += "[";
    for (size_t i = 0; i < s.type_params.size(); ++i) {
      if (i > 0) out += ", ";
      out += s.type_params[i];
    }
    out += "]";
  }
  if (s.fields.empty()) return out;
  out += "\n";
  size_t limit = std::min<size_t>(s.fields.size(), 10);
  for (size_t i = 0; i < limit; ++i) {
    out += "  " + s.fields[i].name + ": " + format_type_ann(s.fields[i].ann.get()) + "\n";
  }
  if (s.fields.size() > limit) {
    out += "  ... (" + std::to_string(s.fields.size() - limit) + " more fields)\n";
  }
  out += "end";
  return out;
}

static std::string format_enum_hover(const EnumDef& e) {
  std::string out = std::string(e.is_private ? "private " : "") + "enum " + e.name;
  if (e.variants.empty()) return out;
  out += "\n";
  size_t limit = std::min<size_t>(e.variants.size(), 10);
  for (size_t i = 0; i < limit; ++i) {
    out += "  " + e.variants[i].name;
    if (!e.variants[i].fields.empty()) {
      out += "(";
      for (size_t j = 0; j < e.variants[i].fields.size(); ++j) {
        if (j > 0) out += ", ";
        out += format_type_ann(e.variants[i].fields[j].get());
      }
      out += ")";
    }
    out += "\n";
  }
  if (e.variants.size() > limit) {
    out += "  ... (" + std::to_string(e.variants.size() - limit) + " more variants)\n";
  }
  out += "end";
  return out;
}

static std::string format_const_hover(const ConstDef& c, const TypePtr& t) {
  std::string out = std::string(c.is_private ? "private " : "") + "const " + c.name + ": ";
  if (c.ann) out += format_type_ann(c.ann.get());
  else if (t) out += type_str(t);
  else out += "any";
  return out;
}

static JsonVal make_range(int line0, int col0, int end_col0) {
  JsonVal start = JsonVal::make_obj();
  start.obj["line"] = JsonVal::make_int(line0 < 0 ? 0 : line0);
  start.obj["character"] = JsonVal::make_int(col0 < 0 ? 0 : col0);
  JsonVal end = JsonVal::make_obj();
  end.obj["line"] = JsonVal::make_int(line0 < 0 ? 0 : line0);
  end.obj["character"] = JsonVal::make_int(end_col0 < 0 ? 0 : end_col0);
  JsonVal r = JsonVal::make_obj();
  r.obj["start"] = std::move(start);
  r.obj["end"] = std::move(end);
  return r;
}

static JsonVal make_location(const fs::path& file, int line1) {
  JsonVal loc = JsonVal::make_obj();
  loc.obj["uri"] = JsonVal::make_str(path_to_uri(file));
  int ln0 = line1 > 0 ? line1 - 1 : 0;
  loc.obj["range"] = make_range(ln0, 0, 0);
  return loc;
}

struct IdentAtPos {
  std::string word;
  std::string qualifier;
  int start_col = 0;
  int end_col = 0;
};

static IdentAtPos extract_ident_at(const std::string& text, int line0, int col0) {
  IdentAtPos res;
  if (line0 < 0 || col0 < 0) return res;
  int cur = 0;
  size_t ls = 0;
  while (cur < line0 && ls < text.size()) {
    if (text[ls] == '\n') ++cur;
    ++ls;
  }
  if (cur != line0) return res;
  size_t le = ls;
  while (le < text.size() && text[le] != '\n' && text[le] != '\r') ++le;
  int line_len = static_cast<int>(le - ls);
  if (line_len == 0) return res;
  int p = col0;
  if (p >= line_len) p = line_len - 1;

  auto is_id = [](unsigned char c) { return std::isalnum(c) != 0 || c == '_'; };
  if (!is_id(static_cast<unsigned char>(text[ls + p]))) {
    if (p > 0 && is_id(static_cast<unsigned char>(text[ls + p - 1]))) {
      --p;
    } else {
      return res;
    }
  }
  int s = p;
  while (s > 0 && is_id(static_cast<unsigned char>(text[ls + s - 1]))) --s;
  int e = p + 1;
  while (e < line_len && is_id(static_cast<unsigned char>(text[ls + e]))) ++e;
  res.word = text.substr(ls + s, static_cast<size_t>(e - s));
  res.start_col = s;
  res.end_col = e;

  if (s >= 2 && text[ls + s - 1] == '.') {
    int qe = s - 1;
    int qs = qe;
    while (qs > 0 && is_id(static_cast<unsigned char>(text[ls + qs - 1]))) --qs;
    if (qs < qe) {
      res.qualifier = text.substr(ls + qs, static_cast<size_t>(qe - qs));
    }
  }
  return res;
}

static TypePtr find_typed_func(const TypedProgram* tp, const std::string& name) {
  if (!tp) return nullptr;
  auto it = tp->globals.find(name);
  if (it != tp->globals.end()) return it->second;
  return nullptr;
}

static std::string qualify_type_name(const Program* ast, const std::string& raw,
                                     const std::string& mod_prefix) {
  if (raw.empty() || !ast || mod_prefix.empty()) return raw;
  if (raw.find('.') != std::string::npos) return raw;
  std::string q = mod_prefix + "." + raw;
  for (const auto& s : ast->structs) {
    if (s.name == q) return q;
  }
  for (const auto& e : ast->enums) {
    if (e.name == q) return q;
  }
  return raw;
}

static std::string func_return_type_str(const Program* ast, const TypedProgram* tp,
                                        const FunctionDef& f) {
  std::string raw;
  if (f.ret_ann) {
    raw = format_type_ann(f.ret_ann.get());
  } else if (TypePtr tf = find_typed_func(tp, f.name)) {
    if (tf->kind == TypeKind::Func && tf->ret) raw = type_str(tf->ret);
  }
  if (raw.empty() || raw == "void") return "";
  std::string mod_prefix;
  auto dot = f.recv_type.rfind('.');
  if (dot != std::string::npos) {
    mod_prefix = f.recv_type.substr(0, dot);
  } else {
    auto fdot = f.name.rfind('.');
    if (fdot != std::string::npos) mod_prefix = f.name.substr(0, fdot);
  }
  return qualify_type_name(ast, raw, mod_prefix);
}

static std::string resolve_expr_type(const Expr* e, const Program* ast, const TypedProgram* tp,
                                     const std::unordered_map<std::string, std::string>& env,
                                     int depth = 0) {
  if (!e || depth > 8) return "";
  if (dynamic_cast<const IntLit*>(e)) return "int";
  if (dynamic_cast<const FloatLit*>(e)) return "float";
  if (dynamic_cast<const BoolLit*>(e)) return "bool";
  if (dynamic_cast<const StringLit*>(e)) return "str";
  if (dynamic_cast<const ArrayLit*>(e)) return "[...]";
  if (dynamic_cast<const DictLit*>(e)) return "{...}";
  if (auto* nm = dynamic_cast<const Name*>(e)) {
    auto it = env.find(nm->id);
    if (it != env.end() && !it->second.empty()) return it->second;
    if (ast) {
      for (const auto& c : ast->consts) {
        if (c.name == nm->id) {
          if (c.ann) return format_type_ann(c.ann.get());
          if (tp) {
            auto ct = tp->const_types.find(c.name);
            if (ct != tp->const_types.end() && ct->second) return type_str(ct->second);
          }
        }
      }
    }
    return "";
  }
  if (auto* fg = dynamic_cast<const FieldGet*>(e)) {
    if (ast) {
      if (auto* bnm = dynamic_cast<const Name*>(fg->base.get())) {
        std::string q = bnm->id + "." + fg->field;
        for (const auto& c : ast->consts) {
          if (c.name == q) {
            if (c.ann) return format_type_ann(c.ann.get());
            if (tp) {
              auto ct = tp->const_types.find(c.name);
              if (ct != tp->const_types.end() && ct->second) return type_str(ct->second);
            }
          }
        }
      }
      std::string bt = resolve_expr_type(fg->base.get(), ast, tp, env, depth + 1);
      if (!bt.empty()) {
        for (int pass = 0; pass < 2; ++pass) {
          for (const auto& s : ast->structs) {
            bool match = (pass == 0) ? (s.name == bt)
                                     : (short_sym_name(s.name) == short_sym_name(bt));
            if (match) {
              for (const auto& fd : s.fields) {
                if (fd.name == fg->field) {
                  std::string mod_pre;
                  auto dot = s.name.rfind('.');
                  if (dot != std::string::npos) mod_pre = s.name.substr(0, dot);
                  return qualify_type_name(ast, format_type_ann(fd.ann.get()), mod_pre);
                }
              }
            }
          }
        }
      }
    }
    return "";
  }
  if (auto* call = dynamic_cast<const Call*>(e)) {
    if (!ast) return "";
    if (auto* nm = dynamic_cast<const Name*>(call->func.get())) {
      for (const auto& s : ast->structs) {
        if (s.name == nm->id) return s.name;
      }
      for (const auto& f : ast->funcs) {
        if (f.name == nm->id && f.recv_type.empty()) {
          return func_return_type_str(ast, tp, f);
        }
      }
      return "";
    }
    if (auto* fg = dynamic_cast<const FieldGet*>(call->func.get())) {
      if (auto* bnm = dynamic_cast<const Name*>(fg->base.get())) {
        std::string q = bnm->id + "." + fg->field;
        for (const auto& s : ast->structs) {
          if (s.name == q) return s.name;
        }
        for (const auto& f : ast->funcs) {
          if (f.name == q && f.recv_type.empty()) {
            return func_return_type_str(ast, tp, f);
          }
        }
        for (const auto& en : ast->enums) {
          if (en.name == bnm->id || short_sym_name(en.name) == bnm->id) {
            for (const auto& v : en.variants) {
              if (v.name == fg->field) return en.name;
            }
          }
        }
      }
      std::string rt = resolve_expr_type(fg->base.get(), ast, tp, env, depth + 1);
      if (!rt.empty()) {
        for (int pass = 0; pass < 2; ++pass) {
          for (const auto& f : ast->funcs) {
            if (f.recv_type.empty() || short_sym_name(f.name) != fg->field) continue;
            bool match = (pass == 0) ? (f.recv_type == rt)
                                     : (short_sym_name(f.recv_type) == short_sym_name(rt));
            if (match) return func_return_type_str(ast, tp, f);
          }
        }
      }
    }
  }
  return "";
}

struct LocalBinding {
  std::string name;
  std::string type_hint;
  int line = 0;
  bool is_param = false;
};

static void collect_locals_in_stmts(const std::vector<StmtPtr>& stmts, int max_line1,
                                    const Program* ast, const TypedProgram* tp,
                                    std::unordered_map<std::string, std::string>& env,
                                    std::vector<LocalBinding>& out) {
  for (const auto& sp : stmts) {
    if (!sp) continue;
    if (sp->line > 0 && sp->line > max_line1) continue;
    if (auto* lt = dynamic_cast<const Let*>(sp.get())) {
      std::string th = lt->ann ? format_type_ann(lt->ann.get())
                               : resolve_expr_type(lt->value.get(), ast, tp, env);
      out.push_back({lt->name, th, lt->line, false});
      if (!th.empty()) env[lt->name] = th;
    } else if (auto* fr = dynamic_cast<const For*>(sp.get())) {
      out.push_back({fr->var, "int", fr->line, false});
      env[fr->var] = "int";
      collect_locals_in_stmts(fr->body, max_line1, ast, tp, env, out);
    } else if (auto* iff = dynamic_cast<const If*>(sp.get())) {
      collect_locals_in_stmts(iff->then_body, max_line1, ast, tp, env, out);
      for (const auto& el : iff->elifs) {
        collect_locals_in_stmts(el.second, max_line1, ast, tp, env, out);
      }
      collect_locals_in_stmts(iff->else_body, max_line1, ast, tp, env, out);
    } else if (auto* wh = dynamic_cast<const While*>(sp.get())) {
      collect_locals_in_stmts(wh->body, max_line1, ast, tp, env, out);
    } else if (auto* mc = dynamic_cast<const Match*>(sp.get())) {
      for (const auto& arm : mc->arms) {
        collect_locals_in_stmts(arm.body, max_line1, ast, tp, env, out);
      }
    }
  }
}

static void collect_func_locals(const Program* ast, const TypedProgram* tp,
                                const FunctionDef* ef, int max_line1,
                                std::vector<LocalBinding>& out) {
  if (!ef) return;
  std::unordered_map<std::string, std::string> env;
  if (!ef->recv_type.empty()) env["self"] = ef->recv_type;
  for (const auto& pm : ef->params) {
    if (pm.ann) env[pm.name] = format_type_ann(pm.ann.get());
  }
  collect_locals_in_stmts(ef->body, max_line1, ast, tp, env, out);
}

static const FunctionDef* find_enclosing_func(const Program& ast, const fs::path& doc_path,
                                              int line1) {
  std::string doc_key = norm_path_key(doc_path);
  const FunctionDef* best = nullptr;
  for (const auto& f : ast.funcs) {
    if (f.is_extern) continue;
    bool same = f.source_file.empty() || norm_path_key(f.source_file) == doc_key;
    if (!same) continue;
    if (f.line > 0 && f.line <= line1) {
      if (!best || f.line > best->line) best = &f;
    }
  }
  return best;
}

static std::string resolve_var_type(const Program* ast, const TypedProgram* tp,
                                    const fs::path& doc_path, int line1,
                                    const std::string& var_name) {
  if (!ast || var_name.empty()) return "";
  if (const FunctionDef* ef = find_enclosing_func(*ast, doc_path, line1)) {
    if (var_name == "self" && !ef->recv_type.empty()) {
      return ef->recv_type;
    }
    for (const auto& pm : ef->params) {
      if (pm.name == var_name && pm.ann) {
        return format_type_ann(pm.ann.get());
      }
    }
    std::vector<LocalBinding> locs;
    collect_func_locals(ast, tp, ef, line1, locs);
    for (auto it = locs.rbegin(); it != locs.rend(); ++it) {
      if (it->name == var_name && !it->type_hint.empty()) {
        return it->type_hint;
      }
    }
  }
  for (const auto& c : ast->consts) {
    if (c.name == var_name) {
      if (c.ann) return format_type_ann(c.ann.get());
      if (tp) {
        auto ct = tp->const_types.find(c.name);
        if (ct != tp->const_types.end() && ct->second) return type_str(ct->second);
      }
    }
  }
  return "";
}

static std::string builtin_hover(const std::string& w, bool is_call) {
  if (w == "print") return "builtin def print(value: any) -> void";
  if (w == "assert") return "builtin def assert(cond: bool) -> void";
  if (w == "is_null") return "builtin def is_null(p: ptr) -> bool";
  if (w == "int_to_ptr") return "builtin def int_to_ptr(n: int) -> ptr";
  if (w == "ptr_to_int") return "builtin def ptr_to_int(p: ptr) -> int";
  if (is_call) {
    if (w == "int") return "builtin def int(x: any) -> int";
    if (w == "i64") return "builtin def i64(x: any) -> i64";
    if (w == "u8") return "builtin def u8(x: any) -> u8";
    if (w == "usize") return "builtin def usize(x: any) -> usize";
    if (w == "float") return "builtin def float(x: any) -> float";
    if (w == "bool") return "builtin def bool(x: any) -> bool";
    if (w == "str") return "builtin def str(x: any) -> str";
  } else {
    if (w == "int") return "builtin type int";
    if (w == "i64") return "builtin type i64";
    if (w == "u8") return "builtin type u8";
    if (w == "usize") return "builtin type usize";
    if (w == "float") return "builtin type float";
    if (w == "bool") return "builtin type bool";
    if (w == "str") return "builtin type str";
    if (w == "ptr") return "builtin type ptr";
    if (w == "void") return "builtin type void";
  }
  return "";
}

static std::string resolve_hover_text(const LspDoc& doc, int line0, int col0,
                                      int& out_sc, int& out_ec) {
  IdentAtPos id = extract_ident_at(doc.text, line0, col0);
  if (id.word.empty()) return "";
  out_sc = id.start_col;
  out_ec = id.end_col;

  const Program* ast = doc.ast.get();
  const TypedProgram* tp = doc.typed.get();
  int line1 = line0 + 1;

  if (ast) {
    // 1. Qualified lookup (module.sym, aliased/re-exported module.sym, or receiver.member)
    if (!id.qualifier.empty()) {
      std::string qname = resolve_qualified_sym(doc, id.qualifier, id.word);
      for (const auto& f : ast->funcs) {
        if (f.name == qname && is_visible_in_doc(doc, f.is_private, f.source_file)) {
          return format_func_sig(f, find_typed_func(tp, f.name));
        }
      }
      for (const auto& s : ast->structs) {
        if (s.name == qname && is_visible_in_doc(doc, s.is_private, s.source_file))
          return format_struct_hover(s);
      }
      for (const auto& e : ast->enums) {
        if (e.name == qname && is_visible_in_doc(doc, e.is_private, e.source_file))
          return format_enum_hover(e);
      }
      for (const auto& c : ast->consts) {
        if (c.name == qname && is_visible_in_doc(doc, c.is_private, c.source_file)) {
          TypePtr ct = (tp && tp->const_types.count(c.name)) ? tp->const_types.at(c.name) : nullptr;
          return format_const_hover(c, ct);
        }
      }
      // Check enum variant: Enum.Variant
      std::string resolved_enum = resolve_unqualified_sym(doc, id.qualifier);
      for (const auto& e : ast->enums) {
        if (e.name == id.qualifier || e.name == resolved_enum ||
            short_sym_name(e.name) == id.qualifier) {
          for (const auto& v : e.variants) {
            if (v.name == id.word) {
              std::string out = "enum variant " + e.name + "." + v.name;
              if (!v.fields.empty()) {
                out += "(";
                for (size_t j = 0; j < v.fields.size(); ++j) {
                  if (j > 0) out += ", ";
                  out += format_type_ann(v.fields[j].get());
                }
                out += ")";
              }
              return out;
            }
          }
        }
      }
      // Check method or field on a struct (via recursive receiver type resolution)
      std::string recv_hint = resolve_var_type(ast, tp, doc.path, line1, id.qualifier);
      if (!recv_hint.empty()) {
        for (const auto& s : ast->structs) {
          if (s.name == recv_hint || short_sym_name(s.name) == short_sym_name(recv_hint)) {
            for (const auto& fd : s.fields) {
              if (fd.name == id.word) {
                return "(field) " + s.name + "." + fd.name + ": " +
                       format_type_ann(fd.ann.get());
              }
            }
          }
        }
        for (const auto& f : ast->funcs) {
          if (!f.recv_type.empty() &&
              (f.recv_type == recv_hint || short_sym_name(f.recv_type) == short_sym_name(recv_hint)) &&
              short_sym_name(f.name) == id.word) {
            return format_func_sig(f, find_typed_func(tp, f.name));
          }
        }
      }
      // Fallback: match any method/function ending with ".word"
      for (const auto& f : ast->funcs) {
        if (!f.recv_type.empty() && short_sym_name(f.name) == id.word) {
          return format_func_sig(f, find_typed_func(tp, f.name));
        }
      }
      for (const auto& s : ast->structs) {
        for (const auto& fd : s.fields) {
          if (fd.name == id.word) {
            return "(field) " + s.name + "." + fd.name + ": " + format_type_ann(fd.ann.get());
          }
        }
      }
    }

    // 2. Local variable or parameter in enclosing function
    if (const FunctionDef* ef = find_enclosing_func(*ast, doc.path, line1)) {
      for (const auto& pm : ef->params) {
        if (pm.name == id.word) {
          std::string tstr = pm.ann ? format_type_ann(pm.ann.get()) : "any";
          return "(param) " + pm.name + ": " + tstr;
        }
      }
      std::vector<LocalBinding> locs;
      collect_func_locals(ast, tp, ef, line1, locs);
      for (auto it = locs.rbegin(); it != locs.rend(); ++it) {
        if (it->name == id.word) {
          return "(local) " + it->name +
                 (it->type_hint.empty() ? "" : (": " + it->type_hint));
        }
      }
    }

    // 3. Top-level function, struct, enum, interface, const (including selective imports)
    std::string resolved_word = resolve_unqualified_sym(doc, id.word);
    for (const auto& f : ast->funcs) {
      if (f.name == resolved_word || f.name == id.word ||
          (f.recv_type.empty() && short_sym_name(f.name) == id.word &&
           is_visible_in_doc(doc, f.is_private, f.source_file))) {
        return format_func_sig(f, find_typed_func(tp, f.name));
      }
    }
    for (const auto& s : ast->structs) {
      if (s.name == resolved_word || s.name == id.word ||
          (short_sym_name(s.name) == id.word &&
           is_visible_in_doc(doc, s.is_private, s.source_file))) {
        return format_struct_hover(s);
      }
    }
    for (const auto& e : ast->enums) {
      if (e.name == resolved_word || e.name == id.word ||
          (short_sym_name(e.name) == id.word &&
           is_visible_in_doc(doc, e.is_private, e.source_file))) {
        return format_enum_hover(e);
      }
    }
    for (const auto& iface : ast->interfaces) {
      if (iface.name == resolved_word || iface.name == id.word ||
          (short_sym_name(iface.name) == id.word &&
           is_visible_in_doc(doc, iface.is_private, iface.source_file))) {
        std::string pfx = iface.is_private ? "private interface " : "interface ";
        return pfx + iface.name + " (" + std::to_string(iface.methods.size()) + " methods)";
      }
    }
    for (const auto& c : ast->consts) {
      if (c.name == resolved_word || c.name == id.word ||
          (short_sym_name(c.name) == id.word &&
           is_visible_in_doc(doc, c.is_private, c.source_file))) {
        TypePtr ct = (tp && tp->const_types.count(c.name)) ? tp->const_types.at(c.name) : nullptr;
        return format_const_hover(c, ct);
      }
    }
  }

  bool is_call = false;
  {
    int cur = 0;
    size_t ls = 0;
    while (cur < line0 && ls < doc.text.size()) {
      if (doc.text[ls] == '\n') ++cur;
      ++ls;
    }
    if (cur == line0) {
      size_t le = ls;
      while (le < doc.text.size() && doc.text[le] != '\n' && doc.text[le] != '\r') ++le;
      size_t pos = ls + static_cast<size_t>(id.end_col);
      while (pos < le && (doc.text[pos] == ' ' || doc.text[pos] == '\t')) ++pos;
      if (pos < le && doc.text[pos] == '(') is_call = true;
    }
  }
  return builtin_hover(id.word, is_call);
}

static bool resolve_definition(const LspDoc& doc, int line0, int col0,
                               fs::path& out_file, int& out_line1) {
  IdentAtPos id = extract_ident_at(doc.text, line0, col0);
  if (id.word.empty() || !doc.ast) return false;
  const Program& ast = *doc.ast;
  int line1 = line0 + 1;

  auto pick_file = [&](const std::string& sf) -> fs::path {
    return sf.empty() ? doc.path : fs::path(sf);
  };

  // 1. Qualified lookup (module.sym, aliased/re-exported module.sym, enum variant, or receiver.member)
  if (!id.qualifier.empty()) {
    std::string qname = resolve_qualified_sym(doc, id.qualifier, id.word);
    for (const auto& f : ast.funcs) {
      if (f.name == qname && is_visible_in_doc(doc, f.is_private, f.source_file)) {
        out_file = pick_file(f.source_file);
        out_line1 = f.line > 0 ? f.line : 1;
        return true;
      }
    }
    for (const auto& s : ast.structs) {
      if (s.name == qname && is_visible_in_doc(doc, s.is_private, s.source_file)) {
        out_file = pick_file(s.source_file);
        out_line1 = s.line > 0 ? s.line : 1;
        return true;
      }
    }
    for (const auto& e : ast.enums) {
      if (e.name == qname && is_visible_in_doc(doc, e.is_private, e.source_file)) {
        out_file = pick_file(e.source_file);
        out_line1 = e.line > 0 ? e.line : 1;
        return true;
      }
    }
    for (const auto& c : ast.consts) {
      if (c.name == qname && is_visible_in_doc(doc, c.is_private, c.source_file)) {
        out_file = pick_file(c.source_file);
        out_line1 = c.line > 0 ? c.line : 1;
        return true;
      }
    }
    // Enum variant lookup: Enum.Variant
    std::string resolved_enum = resolve_unqualified_sym(doc, id.qualifier);
    for (const auto& e : ast.enums) {
      if (e.name == id.qualifier || e.name == resolved_enum ||
          short_sym_name(e.name) == id.qualifier) {
        for (const auto& v : e.variants) {
          if (v.name == id.word) {
            out_file = pick_file(e.source_file);
            out_line1 = v.line > 0 ? v.line : (e.line > 0 ? e.line : 1);
            return true;
          }
        }
      }
    }
    // Receiver-typed struct field & method lookup
    std::string recv_hint = resolve_var_type(&ast, doc.typed.get(), doc.path, line1, id.qualifier);
    if (!recv_hint.empty()) {
      for (int pass = 0; pass < 2; ++pass) {
        for (const auto& s : ast.structs) {
          bool sm = (pass == 0) ? (s.name == recv_hint)
                                : (short_sym_name(s.name) == short_sym_name(recv_hint));
          if (!sm) continue;
          for (const auto& fd : s.fields) {
            if (fd.name == id.word) {
              out_file = pick_file(s.source_file);
              out_line1 = fd.line > 0 ? fd.line : (s.line > 0 ? s.line : 1);
              return true;
            }
          }
        }
        for (const auto& f : ast.funcs) {
          if (f.recv_type.empty() || short_sym_name(f.name) != id.word) continue;
          bool fm = (pass == 0) ? (f.recv_type == recv_hint)
                                : (short_sym_name(f.recv_type) == short_sym_name(recv_hint));
          if (fm) {
            out_file = pick_file(f.source_file);
            out_line1 = f.line > 0 ? f.line : 1;
            return true;
          }
        }
      }
    }
    // Fallback method lookup
    for (const auto& f : ast.funcs) {
      if (!f.recv_type.empty() && short_sym_name(f.name) == id.word) {
        out_file = pick_file(f.source_file);
        out_line1 = f.line > 0 ? f.line : 1;
        return true;
      }
    }
  }

  // 2. Local variable / param in enclosing function
  if (const FunctionDef* ef = find_enclosing_func(ast, doc.path, line1)) {
    for (const auto& pm : ef->params) {
      if (pm.name == id.word) {
        out_file = doc.path;
        out_line1 = ef->line > 0 ? ef->line : 1;
        return true;
      }
    }
    std::vector<LocalBinding> locs;
    collect_func_locals(&ast, doc.typed.get(), ef, line1, locs);
    for (auto it = locs.rbegin(); it != locs.rend(); ++it) {
      if (it->name == id.word) {
        out_file = doc.path;
        out_line1 = it->line > 0 ? it->line : 1;
        return true;
      }
    }
  }

  // 3. Top-level symbols (selective import or exact match first, then short name)
  std::string resolved_word = resolve_unqualified_sym(doc, id.word);
  for (const auto& f : ast.funcs) {
    if (f.name == resolved_word || f.name == id.word) {
      out_file = pick_file(f.source_file);
      out_line1 = f.line > 0 ? f.line : 1;
      return true;
    }
  }
  for (const auto& s : ast.structs) {
    if (s.name == resolved_word || s.name == id.word) {
      out_file = pick_file(s.source_file);
      out_line1 = s.line > 0 ? s.line : 1;
      return true;
    }
  }
  for (const auto& e : ast.enums) {
    if (e.name == resolved_word || e.name == id.word) {
      out_file = pick_file(e.source_file);
      out_line1 = e.line > 0 ? e.line : 1;
      return true;
    }
  }
  for (const auto& iface : ast.interfaces) {
    if (iface.name == resolved_word || iface.name == id.word) {
      out_file = pick_file(iface.source_file);
      out_line1 = iface.line > 0 ? iface.line : 1;
      return true;
    }
  }
  for (const auto& c : ast.consts) {
    if (c.name == resolved_word || c.name == id.word) {
      out_file = pick_file(c.source_file);
      out_line1 = c.line > 0 ? c.line : 1;
      return true;
    }
  }
  // Fallback: short name match across imported modules
  for (const auto& f : ast.funcs) {
    if (short_sym_name(f.name) == id.word) {
      out_file = pick_file(f.source_file);
      out_line1 = f.line > 0 ? f.line : 1;
      return true;
    }
  }
  for (const auto& s : ast.structs) {
    if (short_sym_name(s.name) == id.word) {
      out_file = pick_file(s.source_file);
      out_line1 = s.line > 0 ? s.line : 1;
      return true;
    }
  }
  return false;
}

static JsonVal make_doc_symbol(const std::string& name, const std::string& detail,
                               int kind, int line1, JsonVal children = JsonVal::make_arr()) {
  int ln0 = line1 > 0 ? line1 - 1 : 0;
  JsonVal sym = JsonVal::make_obj();
  sym.obj["name"] = JsonVal::make_str(name);
  if (!detail.empty()) sym.obj["detail"] = JsonVal::make_str(detail);
  sym.obj["kind"] = JsonVal::make_int(kind);
  sym.obj["range"] = make_range(ln0, 0, 0);
  sym.obj["selectionRange"] = make_range(ln0, 0, 0);
  if (!children.arr.empty()) sym.obj["children"] = std::move(children);
  return sym;
}

static JsonVal build_document_symbols(const LspDoc& doc) {
  JsonVal out = JsonVal::make_arr();
  if (!doc.ast) return out;
  const Program& ast = *doc.ast;
  std::string doc_key = norm_path_key(doc.path);
  auto is_local = [&](const std::string& sf) {
    return sf.empty() || norm_path_key(sf) == doc_key;
  };

  struct SymEntry {
    int line;
    JsonVal val;
  };
  std::vector<SymEntry> entries;

  for (const auto& c : ast.consts) {
    if (!is_local(c.source_file)) continue;
    std::string det = c.ann ? format_type_ann(c.ann.get()) : "";
    if (c.is_private) det = det.empty() ? "private" : ("private " + det);
    entries.push_back({c.line, make_doc_symbol(c.name, det, 14, c.line)});
  }
  for (const auto& s : ast.structs) {
    if (!is_local(s.source_file)) continue;
    JsonVal kids = JsonVal::make_arr();
    for (const auto& fd : s.fields) {
      kids.arr.push_back(make_doc_symbol(fd.name, format_type_ann(fd.ann.get()), 8,
                                         fd.line > 0 ? fd.line : s.line));
    }
    for (const auto& f : ast.funcs) {
      if (!is_local(f.source_file)) continue;
      if (f.recv_type == s.name) {
        std::string mdet = f.ret_ann ? format_type_ann(f.ret_ann.get()) : "void";
        if (f.is_private) mdet = "private " + mdet;
        kids.arr.push_back(make_doc_symbol(short_sym_name(f.name), mdet, 6, f.line));
      }
    }
    entries.push_back({s.line, make_doc_symbol(s.name, s.is_private ? "private" : "", 23, s.line, std::move(kids))});
  }
  for (const auto& e : ast.enums) {
    if (!is_local(e.source_file)) continue;
    JsonVal kids = JsonVal::make_arr();
    for (const auto& v : e.variants) {
      kids.arr.push_back(make_doc_symbol(v.name, "", 22, v.line > 0 ? v.line : e.line));
    }
    entries.push_back({e.line, make_doc_symbol(e.name, e.is_private ? "private" : "", 10, e.line, std::move(kids))});
  }
  for (const auto& iface : ast.interfaces) {
    if (!is_local(iface.source_file)) continue;
    JsonVal kids = JsonVal::make_arr();
    for (const auto& m : iface.methods) {
      kids.arr.push_back(make_doc_symbol(m.name,
                                         m.ret_ann ? format_type_ann(m.ret_ann.get()) : "void",
                                         6, m.line > 0 ? m.line : iface.line));
    }
    entries.push_back({iface.line, make_doc_symbol(iface.name, iface.is_private ? "private" : "", 11, iface.line, std::move(kids))});
  }
  for (const auto& f : ast.funcs) {
    if (!is_local(f.source_file)) continue;
    if (!f.recv_type.empty()) continue;  // attached under struct above
    std::string det = f.ret_ann ? format_type_ann(f.ret_ann.get()) : "";
    if (f.is_private) det = det.empty() ? "private" : ("private " + det);
    entries.push_back({f.line, make_doc_symbol(f.name, det, 12, f.line)});
  }

  std::stable_sort(entries.begin(), entries.end(),
                   [](const SymEntry& a, const SymEntry& b) { return a.line < b.line; });
  for (auto& en : entries) out.arr.push_back(std::move(en.val));
  return out;
}

static bool starts_with_ci(const std::string& s, const std::string& prefix) {
  if (prefix.size() > s.size()) return false;
  for (size_t i = 0; i < prefix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(s[i])) !=
        std::tolower(static_cast<unsigned char>(prefix[i]))) {
      return false;
    }
  }
  return true;
}

static void extract_completion_ctx(const std::string& text, int line0, int col0,
                                   std::string& out_qual, std::string& out_prefix) {
  out_qual.clear();
  out_prefix.clear();
  if (line0 < 0 || col0 < 0) return;
  int cur = 0;
  size_t ls = 0;
  while (cur < line0 && ls < text.size()) {
    if (text[ls] == '\n') ++cur;
    ++ls;
  }
  if (cur != line0) return;
  size_t le = ls;
  while (le < text.size() && text[le] != '\n' && text[le] != '\r') ++le;
  int line_len = static_cast<int>(le - ls);
  int p = std::min(col0, line_len);
  auto is_id = [](unsigned char c) { return std::isalnum(c) != 0 || c == '_'; };

  int s = p;
  while (s > 0 && is_id(static_cast<unsigned char>(text[ls + s - 1]))) --s;
  out_prefix = text.substr(ls + s, static_cast<size_t>(p - s));

  if (s >= 1 && text[ls + s - 1] == '.') {
    int qe = s - 1;
    int qs = qe;
    while (qs > 0 && is_id(static_cast<unsigned char>(text[ls + qs - 1]))) --qs;
    if (qs < qe) {
      out_qual = text.substr(ls + qs, static_cast<size_t>(qe - qs));
    }
  }
}

static JsonVal build_completions(const LspDoc& doc, int line0, int col0) {
  std::string qual, prefix;
  extract_completion_ctx(doc.text, line0, col0, qual, prefix);

  struct CompCand {
    int priority;
    std::string label;
    std::string detail;
    int kind;
  };
  std::vector<CompCand> cands;
  std::map<std::string, bool> seen;
  auto add = [&](int prio, const std::string& label, const std::string& detail, int kind) {
    if (label.empty()) return;
    if (!starts_with_ci(label, prefix)) return;
    if (seen.count(label)) return;
    seen[label] = true;
    cands.push_back({prio, label, detail, kind});
  };

  const Program* ast = doc.ast.get();
  const TypedProgram* tp = doc.typed.get();
  int line1 = line0 + 1;

  if (!qual.empty()) {
    if (ast) {
      std::string canonical_mod = resolve_module_prefix(doc, qual);
      std::string qpre = canonical_mod + ".";
      // 1. Qualified module exports (visibility-filtered, alias-aware)
      for (const auto& f : ast->funcs) {
        if (f.name.rfind(qpre, 0) == 0 && f.recv_type.empty() &&
            is_visible_in_doc(doc, f.is_private, f.source_file)) {
          add(1, f.name.substr(qpre.size()), format_func_sig(f, find_typed_func(tp, f.name)), 3);
        }
      }
      for (const auto& s : ast->structs) {
        if (s.name.rfind(qpre, 0) == 0 &&
            is_visible_in_doc(doc, s.is_private, s.source_file)) {
          add(2, s.name.substr(qpre.size()), "struct " + s.name, 22);
        }
      }
      for (const auto& e : ast->enums) {
        if (e.name.rfind(qpre, 0) == 0 &&
            is_visible_in_doc(doc, e.is_private, e.source_file)) {
          add(2, e.name.substr(qpre.size()), "enum " + e.name, 13);
        }
      }
      for (const auto& c : ast->consts) {
        if (c.name.rfind(qpre, 0) == 0 &&
            is_visible_in_doc(doc, c.is_private, c.source_file)) {
          add(2, c.name.substr(qpre.size()), c.ann ? format_type_ann(c.ann.get()) : "const", 21);
        }
      }
      // 1b. Re-exported symbols on this module alias
      auto rmit = doc.import_info.mod_member_rewrites.find(qual);
      if (rmit != doc.import_info.mod_member_rewrites.end()) {
        for (const auto& kv : rmit->second) {
          const std::string& exp_name = kv.first;
          std::string target_full = kv.second.first.empty()
                                        ? kv.second.second
                                        : (kv.second.first + "." + kv.second.second);
          bool matched = false;
          for (const auto& f : ast->funcs) {
            if (f.name == target_full && f.recv_type.empty()) {
              add(1, exp_name, format_func_sig(f, find_typed_func(tp, f.name)), 3);
              matched = true;
              break;
            }
          }
          if (!matched) {
            for (const auto& s : ast->structs) {
              if (s.name == target_full) {
                add(2, exp_name, "struct " + s.name, 22);
                matched = true;
                break;
              }
            }
          }
          if (!matched) {
            for (const auto& e : ast->enums) {
              if (e.name == target_full) {
                add(2, exp_name, "enum " + e.name, 13);
                matched = true;
                break;
              }
            }
          }
          if (!matched) {
            for (const auto& c : ast->consts) {
              if (c.name == target_full) {
                add(2, exp_name, c.ann ? format_type_ann(c.ann.get()) : "const", 21);
                break;
              }
            }
          }
        }
      }
      // 2. Enum variants
      for (const auto& e : ast->enums) {
        if (e.name == qual || short_sym_name(e.name) == qual) {
          for (const auto& v : e.variants) {
            add(1, v.name, e.name + "." + v.name, 20);
          }
        }
      }
      // 3. Struct fields & methods via resolved receiver type
      std::string recv_hint = resolve_var_type(ast, tp, doc.path, line1, qual);
      if (!recv_hint.empty()) {
        bool matched_exact_struct = false;
        for (const auto& s : ast->structs) {
          if (s.name == recv_hint) {
            matched_exact_struct = true;
            for (const auto& fd : s.fields) {
              add(1, fd.name, format_type_ann(fd.ann.get()), 5);
            }
          }
        }
        if (!matched_exact_struct) {
          for (const auto& s : ast->structs) {
            if (short_sym_name(s.name) == short_sym_name(recv_hint)) {
              for (const auto& fd : s.fields) {
                add(1, fd.name, format_type_ann(fd.ann.get()), 5);
              }
            }
          }
        }
        bool matched_exact_method = false;
        for (const auto& f : ast->funcs) {
          if (!f.recv_type.empty() && f.recv_type == recv_hint) {
            matched_exact_method = true;
            add(1, short_sym_name(f.name), format_func_sig(f, find_typed_func(tp, f.name)), 2);
          }
        }
        if (!matched_exact_method) {
          for (const auto& f : ast->funcs) {
            if (!f.recv_type.empty() &&
                short_sym_name(f.recv_type) == short_sym_name(recv_hint)) {
              add(1, short_sym_name(f.name), format_func_sig(f, find_typed_func(tp, f.name)), 2);
            }
          }
        }
        // Built-in methods only when receiver is actually str / list / dict
        if (recv_hint == "str") {
          add(2, "len", "() -> int", 2);
        } else if (recv_hint[0] == '[') {
          add(2, "len", "() -> int", 2);
          add(2, "push", "(item) -> void", 2);
          add(2, "pop", "() -> T", 2);
          add(2, "clear", "() -> void", 2);
        } else if (recv_hint[0] == '{') {
          add(2, "len", "() -> int", 2);
          add(2, "has", "(key) -> bool", 2);
          add(2, "keys", "() -> [K]", 2);
          add(2, "clear", "() -> void", 2);
        }
      }
    }
  } else {
    if (ast) {
      // 1. Enclosing function params & locals
      if (const FunctionDef* ef = find_enclosing_func(*ast, doc.path, line1)) {
        for (const auto& pm : ef->params) {
          add(1, pm.name, pm.ann ? format_type_ann(pm.ann.get()) : "param", 6);
        }
        std::vector<LocalBinding> locs;
        collect_func_locals(ast, tp, ef, line1, locs);
        for (const auto& lb : locs) {
          add(1, lb.name, lb.type_hint.empty() ? "local" : lb.type_hint, 6);
        }
      }
      // 2. Top-level symbols in current file + module aliases
      std::string doc_key = norm_path_key(doc.path);
      for (const auto& f : ast->funcs) {
        if (!f.recv_type.empty()) continue;
        auto dot = f.name.find('.');
        if (dot == std::string::npos) {
          add(2, f.name, format_func_sig(f, find_typed_func(tp, f.name)), 3);
        } else {
          add(3, f.name.substr(0, dot), "module", 9);
        }
      }
      for (const auto& s : ast->structs) {
        auto dot = s.name.find('.');
        if (dot == std::string::npos) {
          add(2, s.name, "struct " + s.name, 22);
        } else {
          add(3, s.name.substr(0, dot), "module", 9);
        }
      }
      for (const auto& e : ast->enums) {
        auto dot = e.name.find('.');
        if (dot == std::string::npos) {
          add(2, e.name, "enum " + e.name, 13);
        } else {
          add(3, e.name.substr(0, dot), "module", 9);
        }
      }
      for (const auto& c : ast->consts) {
        auto dot = c.name.find('.');
        if (dot == std::string::npos) {
          add(2, c.name, c.ann ? format_type_ann(c.ann.get()) : "const", 21);
        } else {
          add(3, c.name.substr(0, dot), "module", 9);
        }
      }
      // 2b. Local module aliases and selective imports
      for (const auto& kv : doc.import_info.mod_aliases) {
        add(2, kv.first, "module " + kv.second, 9);
      }
      for (const auto& kv : doc.import_info.selective) {
        std::string target_full = kv.second.first.empty()
                                      ? kv.second.second
                                      : (kv.second.first + "." + kv.second.second);
        add(2, kv.first, "imported " + target_full, 3);
      }
      (void)doc_key;
    }
    // 3. Builtins & keywords
    static const char* kBuiltins[] = {
        "print", "assert", "int", "i64", "u8", "usize", "float",
        "bool", "str", "is_null", "int_to_ptr", "ptr_to_int"};
    for (const char* b : kBuiltins) add(4, b, "builtin", 3);

    static const char* kKeywords[] = {
        "def", "let", "mut", "if", "elif", "else", "while", "for", "in",
        "match", "case", "return", "break", "continue", "struct", "enum",
        "interface", "impl", "const", "import", "from", "as", "pub", "private",
        "extern", "defer", "true", "false", "end", "and", "or", "not"};
    for (const char* kw : kKeywords) add(5, kw, "keyword", 14);
  }

  std::sort(cands.begin(), cands.end(), [](const CompCand& a, const CompCand& b) {
    if (a.priority != b.priority) return a.priority < b.priority;
    return a.label < b.label;
  });

  JsonVal out = JsonVal::make_arr();
  size_t limit = std::min<size_t>(cands.size(), 40);
  for (size_t i = 0; i < limit; ++i) {
    JsonVal it = JsonVal::make_obj();
    it.obj["label"] = JsonVal::make_str(cands[i].label);
    it.obj["kind"] = JsonVal::make_int(cands[i].kind);
    if (!cands[i].detail.empty()) it.obj["detail"] = JsonVal::make_str(cands[i].detail);
    out.arr.push_back(std::move(it));
  }
  return out;
}

static JsonVal build_signature_help(const LspDoc& doc, int line0, int col0) {
  if (!doc.ast || line0 < 0 || col0 <= 0) return JsonVal::make_null();
  int cur = 0;
  size_t ls = 0;
  while (cur < line0 && ls < doc.text.size()) {
    if (doc.text[ls] == '\n') ++cur;
    ++ls;
  }
  if (cur != line0) return JsonVal::make_null();
  size_t le = ls;
  while (le < doc.text.size() && doc.text[le] != '\n' && doc.text[le] != '\r') ++le;
  int line_len = static_cast<int>(le - ls);
  int p = std::min(col0, line_len);

  // Scan backward from cursor to find enclosing '(' and count top-level commas.
  int depth = 0;
  int active_param = 0;
  int paren_pos = -1;
  bool in_str = false;
  for (int i = p - 1; i >= 0; --i) {
    char c = doc.text[ls + i];
    if (c == '"') {
      in_str = !in_str;
      continue;
    }
    if (in_str) continue;
    if (c == ')' || c == ']' || c == '}') {
      ++depth;
    } else if (c == '(' || c == '[' || c == '{') {
      if (depth == 0) {
        if (c == '(') paren_pos = i;
        break;
      }
      --depth;
    } else if (c == ',' && depth == 0) {
      ++active_param;
    }
  }
  if (paren_pos <= 0) return JsonVal::make_null();

  // Extract callee name (and optional qualifier) immediately before '('
  int end_id = paren_pos;
  while (end_id > 0 && (doc.text[ls + end_id - 1] == ' ' || doc.text[ls + end_id - 1] == '\t')) {
    --end_id;
  }
  auto is_id = [](unsigned char c) { return std::isalnum(c) != 0 || c == '_'; };
  int start_id = end_id;
  while (start_id > 0 && is_id(static_cast<unsigned char>(doc.text[ls + start_id - 1]))) {
    --start_id;
  }
  if (start_id == end_id) return JsonVal::make_null();
  std::string callee = doc.text.substr(ls + start_id, static_cast<size_t>(end_id - start_id));
  std::string qual;
  if (start_id >= 2 && doc.text[ls + start_id - 1] == '.') {
    int qe = start_id - 1;
    int qs = qe;
    while (qs > 0 && is_id(static_cast<unsigned char>(doc.text[ls + qs - 1]))) --qs;
    if (qs < qe) qual = doc.text.substr(ls + qs, static_cast<size_t>(qe - qs));
  }

  const Program& ast = *doc.ast;
  const TypedProgram* tp = doc.typed.get();
  std::string sig_label;
  JsonVal params_arr = JsonVal::make_arr();

  const FunctionDef* matched_fn = nullptr;
  if (!qual.empty()) {
    std::string qname = resolve_qualified_sym(doc, qual, callee);
    for (const auto& f : ast.funcs) {
      if (f.name == qname && is_visible_in_doc(doc, f.is_private, f.source_file)) {
        matched_fn = &f;
        break;
      }
    }
    if (!matched_fn) {
      std::string rtype = resolve_var_type(&ast, tp, doc.path, line0 + 1, qual);
      if (!rtype.empty()) {
        for (int pass = 0; pass < 2 && !matched_fn; ++pass) {
          for (const auto& f : ast.funcs) {
            if (f.recv_type.empty() || short_sym_name(f.name) != callee) continue;
            bool match = (pass == 0) ? (f.recv_type == rtype)
                                     : (short_sym_name(f.recv_type) == short_sym_name(rtype));
            if (match) {
              matched_fn = &f;
              break;
            }
          }
        }
      }
    }
    if (!matched_fn) {
      for (const auto& f : ast.funcs) {
        if (!f.recv_type.empty() && short_sym_name(f.name) == callee) {
          matched_fn = &f;
          break;
        }
      }
    }
  } else {
    std::string resolved_callee = resolve_unqualified_sym(doc, callee);
    for (const auto& f : ast.funcs) {
      if (f.name == resolved_callee || f.name == callee) {
        matched_fn = &f;
        break;
      }
    }
  }

  if (matched_fn) {
    sig_label = format_func_sig(*matched_fn, find_typed_func(tp, matched_fn->name));
    for (const auto& pm : matched_fn->params) {
      if (!matched_fn->recv_type.empty() && pm.name == "self") continue;
      JsonVal po = JsonVal::make_obj();
      std::string pl = (pm.is_mut ? "mut " : "") + pm.name;
      if (pm.ann) pl += ": " + format_type_ann(pm.ann.get());
      po.obj["label"] = JsonVal::make_str(pl);
      params_arr.arr.push_back(std::move(po));
    }
  } else {
    // Check struct constructor
    std::string qstruct = qual.empty() ? resolve_unqualified_sym(doc, callee)
                                       : resolve_qualified_sym(doc, qual, callee);
    for (const auto& s : ast.structs) {
      if ((s.name == qstruct || (qual.empty() && short_sym_name(s.name) == callee)) &&
          is_visible_in_doc(doc, s.is_private, s.source_file)) {
        sig_label = s.name + "(";
        for (size_t i = 0; i < s.fields.size(); ++i) {
          if (i > 0) sig_label += ", ";
          std::string fl = s.fields[i].name + ": " + format_type_ann(s.fields[i].ann.get());
          sig_label += fl;
          JsonVal po = JsonVal::make_obj();
          po.obj["label"] = JsonVal::make_str(fl);
          params_arr.arr.push_back(std::move(po));
        }
        sig_label += ")";
        break;
      }
    }
  }

  if (sig_label.empty()) return JsonVal::make_null();
  JsonVal sig = JsonVal::make_obj();
  sig.obj["label"] = JsonVal::make_str(sig_label);
  sig.obj["parameters"] = std::move(params_arr);
  JsonVal sigs = JsonVal::make_arr();
  sigs.arr.push_back(std::move(sig));
  JsonVal res = JsonVal::make_obj();
  res.obj["signatures"] = std::move(sigs);
  res.obj["activeSignature"] = JsonVal::make_int(0);
  res.obj["activeParameter"] = JsonVal::make_int(active_param);
  return res;
}

static bool is_mylang_keyword(const std::string& w) {
  static const char* kKws[] = {
      "def", "let", "mut", "if", "elif", "else", "while", "for", "in",
      "match", "case", "return", "break", "continue", "struct", "enum",
      "interface", "impl", "const", "import", "from", "as", "extern",
      "defer", "true", "false", "end", "and", "or", "not", "self", "void"};
  for (const char* kw : kKws) {
    if (w == kw) return true;
  }
  return false;
}

static bool is_valid_ident(const std::string& s) {
  if (s.empty() || is_mylang_keyword(s)) return false;
  unsigned char c0 = static_cast<unsigned char>(s[0]);
  if (!(std::isalpha(c0) || c0 == '_')) return false;
  for (size_t i = 1; i < s.size(); ++i) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (!(std::isalnum(c) || c == '_')) return false;
  }
  return true;
}

struct SymOccurrence {
  std::string uri;
  int line0 = 0;
  int start_col = 0;
  int end_col = 0;
};

static void scan_ident_occurrences(const std::string& uri, const std::string& text,
                                   const std::string& word, int min_line0, int max_line0,
                                   bool skip_after_dot, std::vector<SymOccurrence>& out) {
  auto is_id = [](unsigned char c) { return std::isalnum(c) != 0 || c == '_'; };
  int line0 = 0;
  size_t pos = 0;
  const size_t n = text.size();
  while (pos <= n) {
    size_t le = pos;
    while (le < n && text[le] != '\n') ++le;
    if (line0 >= min_line0 && (max_line0 < 0 || line0 <= max_line0)) {
      bool in_str = false;
      char quote = 0;
      size_t i = pos;
      while (i < le) {
        char c = text[i];
        if (in_str) {
          if (c == '\\' && i + 1 < le) {
            i += 2;
            continue;
          }
          if (c == quote) in_str = false;
          ++i;
          continue;
        }
        if (c == '#') break;
        if (c == '"' || c == '\'') {
          in_str = true;
          quote = c;
          ++i;
          continue;
        }
        if (is_id(static_cast<unsigned char>(c))) {
          size_t s = i;
          while (i < le && is_id(static_cast<unsigned char>(text[i]))) ++i;
          if (i - s == word.size() && text.compare(s, word.size(), word) == 0) {
            bool after_dot = (s > pos && text[s - 1] == '.');
            if (!(skip_after_dot && after_dot)) {
              out.push_back({uri, line0, static_cast<int>(s - pos), static_cast<int>(i - pos)});
            }
          }
          continue;
        }
        ++i;
      }
    }
    if (le >= n) break;
    pos = le + 1;
    ++line0;
    if (max_line0 >= 0 && line0 > max_line0) break;
  }
}

static int find_func_end_line0(const std::string& text, int start_line0) {
  int line0 = 0;
  size_t pos = 0;
  const size_t n = text.size();
  int last_line0 = start_line0;
  while (pos <= n) {
    size_t le = pos;
    while (le < n && text[le] != '\n') ++le;
    if (line0 > start_line0) {
      size_t trim = pos;
      while (trim < le && (text[trim] == ' ' || text[trim] == '\t')) ++trim;
      int indent = static_cast<int>(trim - pos);
      std::string trimmed = text.substr(trim, le - trim);
      while (!trimmed.empty() && (trimmed.back() == '\r' || trimmed.back() == ' ')) {
        trimmed.pop_back();
      }
      if (indent == 0 && trimmed == "end") {
        return line0;
      }
      if (indent == 0 && (trimmed.rfind("def ", 0) == 0 || trimmed.rfind("struct ", 0) == 0 ||
                          trimmed.rfind("enum ", 0) == 0 || trimmed.rfind("impl ", 0) == 0 ||
                          trimmed.rfind("interface ", 0) == 0)) {
        return line0 - 1;
      }
    }
    last_line0 = line0;
    if (le >= n) break;
    pos = le + 1;
    ++line0;
  }
  return last_line0;
}

static std::vector<SymOccurrence> collect_symbol_occurrences(
    const std::unordered_map<std::string, LspDoc>& open_docs, const LspDoc& doc, int line0,
    int col0) {
  std::vector<SymOccurrence> out;
  IdentAtPos id = extract_ident_at(doc.text, line0, col0);
  if (id.word.empty() || is_mylang_keyword(id.word)) return out;

  bool is_local = false;
  int min_ln0 = 0;
  int max_ln0 = -1;
  if (id.qualifier.empty() && doc.ast) {
    int line1 = line0 + 1;
    if (const FunctionDef* ef = find_enclosing_func(*doc.ast, doc.path, line1)) {
      for (const auto& pm : ef->params) {
        if (pm.name == id.word) {
          is_local = true;
          break;
        }
      }
      if (!is_local) {
        std::vector<LocalBinding> locs;
        collect_func_locals(doc.ast.get(), doc.typed.get(), ef, 1000000, locs);
        for (const auto& lb : locs) {
          if (lb.name == id.word) {
            is_local = true;
            break;
          }
        }
      }
      if (is_local && ef->line > 0) {
        min_ln0 = ef->line - 1;
        max_ln0 = find_func_end_line0(doc.text, min_ln0);
      }
    }
  }

  if (is_local) {
    scan_ident_occurrences(doc.uri, doc.text, id.word, min_ln0, max_ln0, true, out);
    return out;
  }

  // Non-local symbol: search current document first, then other open documents.
  scan_ident_occurrences(doc.uri, doc.text, id.word, 0, -1, false, out);
  std::string cur_key = norm_path_key(doc.path);
  for (const auto& kv : open_docs) {
    if (norm_path_key(kv.second.path) == cur_key) continue;
    scan_ident_occurrences(kv.second.uri, kv.second.text, id.word, 0, -1, false, out);
  }
  return out;
}

static JsonVal build_references(const std::unordered_map<std::string, LspDoc>& open_docs,
                                const LspDoc& doc, int line0, int col0) {
  auto occs = collect_symbol_occurrences(open_docs, doc, line0, col0);
  JsonVal arr = JsonVal::make_arr();
  for (const auto& o : occs) {
    JsonVal loc = JsonVal::make_obj();
    loc.obj["uri"] = JsonVal::make_str(o.uri);
    loc.obj["range"] = make_range(o.line0, o.start_col, o.end_col);
    arr.arr.push_back(std::move(loc));
  }
  return arr;
}

static JsonVal build_rename(const std::unordered_map<std::string, LspDoc>& open_docs,
                            const LspDoc& doc, int line0, int col0,
                            const std::string& new_name) {
  if (!is_valid_ident(new_name)) return JsonVal::make_null();
  auto occs = collect_symbol_occurrences(open_docs, doc, line0, col0);
  if (occs.empty()) return JsonVal::make_null();

  JsonVal changes = JsonVal::make_obj();
  for (const auto& o : occs) {
    if (changes.obj.find(o.uri) == changes.obj.end()) {
      changes.obj[o.uri] = JsonVal::make_arr();
    }
    JsonVal te = JsonVal::make_obj();
    te.obj["range"] = make_range(o.line0, o.start_col, o.end_col);
    te.obj["newText"] = JsonVal::make_str(new_name);
    changes.obj[o.uri].arr.push_back(std::move(te));
  }
  JsonVal edit = JsonVal::make_obj();
  edit.obj["changes"] = std::move(changes);
  return edit;
}

static void collect_expr_reads(const Expr* e, std::unordered_set<std::string>& reads);
static void collect_stmt_reads(const std::vector<StmtPtr>& stmts,
                               std::unordered_set<std::string>& reads);

static void collect_expr_reads(const Expr* e, std::unordered_set<std::string>& reads) {
  if (!e) return;
  if (auto* nm = dynamic_cast<const Name*>(e)) {
    reads.insert(nm->id);
  } else if (auto* uo = dynamic_cast<const UnaryOp*>(e)) {
    collect_expr_reads(uo->operand.get(), reads);
  } else if (auto* bo = dynamic_cast<const BinOp*>(e)) {
    collect_expr_reads(bo->left.get(), reads);
    collect_expr_reads(bo->right.get(), reads);
  } else if (auto* ca = dynamic_cast<const Call*>(e)) {
    collect_expr_reads(ca->func.get(), reads);
    for (const auto& a : ca->args) collect_expr_reads(a.get(), reads);
  } else if (auto* ix = dynamic_cast<const Index*>(e)) {
    collect_expr_reads(ix->base.get(), reads);
    collect_expr_reads(ix->index.get(), reads);
  } else if (auto* sl = dynamic_cast<const Slice*>(e)) {
    collect_expr_reads(sl->base.get(), reads);
    collect_expr_reads(sl->start.get(), reads);
    collect_expr_reads(sl->end_excl.get(), reads);
  } else if (auto* fg = dynamic_cast<const FieldGet*>(e)) {
    collect_expr_reads(fg->base.get(), reads);
  } else if (auto* tr = dynamic_cast<const TryExpr*>(e)) {
    collect_expr_reads(tr->operand.get(), reads);
  } else if (auto* gi = dynamic_cast<const GenericInst*>(e)) {
    collect_expr_reads(gi->base.get(), reads);
  } else if (auto* al = dynamic_cast<const ArrayLit*>(e)) {
    for (const auto& el : al->elems) collect_expr_reads(el.get(), reads);
  } else if (auto* dl = dynamic_cast<const DictLit*>(e)) {
    for (const auto& kv : dl->entries) {
      collect_expr_reads(kv.first.get(), reads);
      collect_expr_reads(kv.second.get(), reads);
    }
  } else if (auto* lm = dynamic_cast<const Lambda*>(e)) {
    collect_stmt_reads(lm->body, reads);
  } else if (auto* rg = dynamic_cast<const Range*>(e)) {
    collect_expr_reads(rg->start.get(), reads);
    collect_expr_reads(rg->end_excl.get(), reads);
  }
}

static void collect_stmt_reads(const std::vector<StmtPtr>& stmts,
                               std::unordered_set<std::string>& reads) {
  for (const auto& sp : stmts) {
    if (!sp) continue;
    if (auto* es = dynamic_cast<const ExprStmt*>(sp.get())) {
      collect_expr_reads(es->expr.get(), reads);
    } else if (auto* lt = dynamic_cast<const Let*>(sp.get())) {
      collect_expr_reads(lt->value.get(), reads);
    } else if (auto* as = dynamic_cast<const Assign*>(sp.get())) {
      collect_expr_reads(as->value.get(), reads);
    } else if (auto* ia = dynamic_cast<const IndexAssign*>(sp.get())) {
      collect_expr_reads(ia->base.get(), reads);
      collect_expr_reads(ia->index.get(), reads);
      collect_expr_reads(ia->value.get(), reads);
    } else if (auto* fa = dynamic_cast<const FieldAssign*>(sp.get())) {
      collect_expr_reads(fa->base.get(), reads);
      collect_expr_reads(fa->value.get(), reads);
    } else if (auto* aa = dynamic_cast<const AugAssign*>(sp.get())) {
      reads.insert(aa->name);
      collect_expr_reads(aa->value.get(), reads);
    } else if (auto* rt = dynamic_cast<const Return*>(sp.get())) {
      collect_expr_reads(rt->value.get(), reads);
    } else if (auto* df = dynamic_cast<const Defer*>(sp.get())) {
      std::vector<StmtPtr> dummy;
      if (df->stmt) {
        if (auto* es2 = dynamic_cast<const ExprStmt*>(df->stmt.get())) {
          collect_expr_reads(es2->expr.get(), reads);
        }
      }
      (void)dummy;
    } else if (auto* iff = dynamic_cast<const If*>(sp.get())) {
      collect_expr_reads(iff->cond.get(), reads);
      collect_stmt_reads(iff->then_body, reads);
      for (const auto& el : iff->elifs) {
        collect_expr_reads(el.first.get(), reads);
        collect_stmt_reads(el.second, reads);
      }
      collect_stmt_reads(iff->else_body, reads);
    } else if (auto* wh = dynamic_cast<const While*>(sp.get())) {
      collect_expr_reads(wh->cond.get(), reads);
      collect_stmt_reads(wh->body, reads);
    } else if (auto* fr = dynamic_cast<const For*>(sp.get())) {
      collect_expr_reads(fr->iterable.get(), reads);
      collect_stmt_reads(fr->body, reads);
    } else if (auto* mc = dynamic_cast<const Match*>(sp.get())) {
      collect_expr_reads(mc->scrutinee.get(), reads);
      for (const auto& arm : mc->arms) {
        collect_stmt_reads(arm.body, reads);
      }
    }
  }
}

static void find_ident_span_on_line(const std::string& text, int line0, const std::string& name,
                                    int& out_sc, int& out_ec) {
  int cur = 0;
  size_t ls = 0;
  while (cur < line0 && ls < text.size()) {
    if (text[ls] == '\n') ++cur;
    ++ls;
  }
  size_t le = ls;
  while (le < text.size() && text[le] != '\n' && text[le] != '\r') ++le;
  auto is_id = [](unsigned char c) { return std::isalnum(c) != 0 || c == '_'; };
  size_t i = ls;
  while (i < le) {
    if (text[i] == '#') break;
    if (is_id(static_cast<unsigned char>(text[i]))) {
      size_t s = i;
      while (i < le && is_id(static_cast<unsigned char>(text[i]))) ++i;
      if (i - s == name.size() && text.compare(s, name.size(), name) == 0) {
        out_sc = static_cast<int>(s - ls);
        out_ec = static_cast<int>(i - ls);
        return;
      }
      continue;
    }
    ++i;
  }
  size_t ts = ls;
  while (ts < le && (text[ts] == ' ' || text[ts] == '\t')) ++ts;
  out_sc = static_cast<int>(ts - ls);
  out_ec = static_cast<int>(le - ls);
  if (out_ec <= out_sc) out_ec = out_sc + 1;
}

static void lint_stmts_block(const std::vector<StmtPtr>& stmts, const std::string& text,
                             const std::unordered_set<std::string>& reads,
                             const std::unordered_set<std::string>& outer_scope,
                             bool is_nested, std::vector<SavedDiag>& out) {
  std::unordered_set<std::string> local_scope = outer_scope;
  bool terminated = false;
  for (const auto& sp : stmts) {
    if (!sp) continue;
    if (terminated) {
      if (sp->line > 0) {
        int ln0 = sp->line - 1;
        int sc = 0, ec = 1;
        find_ident_span_on_line(text, ln0, "", sc, ec);
        out.push_back({ln0, sc, ec, 2, "unreachable code"});
      }
      break;
    }
    if (auto* lt = dynamic_cast<const Let*>(sp.get())) {
      if (!lt->name.empty() && lt->name[0] != '_' && lt->line > 0) {
        int ln0 = lt->line - 1;
        int sc = 0, ec = 1;
        find_ident_span_on_line(text, ln0, lt->name, sc, ec);
        if (reads.find(lt->name) == reads.end()) {
          out.push_back({ln0, sc, ec, 2, "unused variable '" + lt->name + "'"});
        } else if (is_nested && outer_scope.find(lt->name) != outer_scope.end()) {
          out.push_back({ln0, sc, ec, 2,
                         "variable '" + lt->name + "' shadows an outer binding"});
        }
      }
      local_scope.insert(lt->name);
      if (auto* lm = dynamic_cast<const Lambda*>(lt->value.get())) {
        std::unordered_set<std::string> lreads;
        collect_stmt_reads(lm->body, lreads);
        std::unordered_set<std::string> lscope = local_scope;
        for (const auto& pm : lm->params) lscope.insert(pm.name);
        lint_stmts_block(lm->body, text, lreads, lscope, false, out);
      }
    } else if (auto* iff = dynamic_cast<const If*>(sp.get())) {
      lint_stmts_block(iff->then_body, text, reads, local_scope, true, out);
      for (const auto& el : iff->elifs) {
        lint_stmts_block(el.second, text, reads, local_scope, true, out);
      }
      lint_stmts_block(iff->else_body, text, reads, local_scope, true, out);
    } else if (auto* wh = dynamic_cast<const While*>(sp.get())) {
      lint_stmts_block(wh->body, text, reads, local_scope, true, out);
    } else if (auto* fr = dynamic_cast<const For*>(sp.get())) {
      std::unordered_set<std::string> fscope = local_scope;
      fscope.insert(fr->var);
      lint_stmts_block(fr->body, text, reads, fscope, true, out);
    } else if (auto* mc = dynamic_cast<const Match*>(sp.get())) {
      for (const auto& arm : mc->arms) {
        std::unordered_set<std::string> ascope = local_scope;
        for (const auto& b : arm.pat.bindings) ascope.insert(b);
        lint_stmts_block(arm.body, text, reads, ascope, true, out);
      }
    } else if (dynamic_cast<const Return*>(sp.get()) ||
               dynamic_cast<const Break*>(sp.get()) ||
               dynamic_cast<const Continue*>(sp.get())) {
      terminated = true;
    }
  }
}

static void collect_doc_warnings(const LspDoc& doc, std::vector<SavedDiag>& out) {
  if (!doc.ast) return;
  std::string doc_key = norm_path_key(doc.path);
  for (const auto& f : doc.ast->funcs) {
    if (f.is_extern) continue;
    bool same = f.source_file.empty() || norm_path_key(f.source_file) == doc_key;
    if (!same) continue;
    std::unordered_set<std::string> reads;
    collect_stmt_reads(f.body, reads);
    std::unordered_set<std::string> scope;
    for (const auto& pm : f.params) scope.insert(pm.name);
    lint_stmts_block(f.body, doc.text, reads, scope, false, out);
  }
}

static bool is_known_stdlib_mod(const std::string& m) {
  static const char* kMods[] = {
      "str", "fs", "path", "os", "json", "toml", "gui", "math", "process", "time",
      "http", "net", "regex", "crypto", "env", "bytes", "collections", "csv",
      "fmt", "hash", "io", "log", "random", "sort", "sync", "sys", "test", "url", "uuid"};
  for (const char* km : kMods) {
    if (m == km) return true;
  }
  return false;
}

static int find_import_insert_line0(const std::string& text) {
  int line0 = 0;
  int insert_at = 0;
  size_t pos = 0;
  while (pos <= text.size()) {
    size_t le = pos;
    while (le < text.size() && text[le] != '\n') ++le;
    size_t ts = pos;
    while (ts < le && (text[ts] == ' ' || text[ts] == '\t')) ++ts;
    std::string tr = text.substr(ts, le - ts);
    if (tr.rfind("import ", 0) == 0 || tr.rfind("from ", 0) == 0 ||
        tr.rfind("pub import ", 0) == 0 || tr.rfind("pub from ", 0) == 0) {
      insert_at = line0 + 1;
    } else if (!tr.empty() && tr[0] != '#' && tr[0] != '\r') {
      break;
    }
    if (le >= text.size()) break;
    pos = le + 1;
    ++line0;
  }
  return insert_at;
}

static JsonVal make_quickfix_action(const std::string& title, const std::string& uri,
                                    int sl, int sc, int el, int ec,
                                    const std::string& new_text) {
  JsonVal te = JsonVal::make_obj();
  JsonVal st = JsonVal::make_obj();
  st.obj["line"] = JsonVal::make_int(sl);
  st.obj["character"] = JsonVal::make_int(sc);
  JsonVal en = JsonVal::make_obj();
  en.obj["line"] = JsonVal::make_int(el);
  en.obj["character"] = JsonVal::make_int(ec);
  JsonVal rng = JsonVal::make_obj();
  rng.obj["start"] = std::move(st);
  rng.obj["end"] = std::move(en);
  te.obj["range"] = std::move(rng);
  te.obj["newText"] = JsonVal::make_str(new_text);

  JsonVal edits = JsonVal::make_arr();
  edits.arr.push_back(std::move(te));
  JsonVal changes = JsonVal::make_obj();
  changes.obj[uri] = std::move(edits);
  JsonVal wedit = JsonVal::make_obj();
  wedit.obj["changes"] = std::move(changes);

  JsonVal act = JsonVal::make_obj();
  act.obj["title"] = JsonVal::make_str(title);
  act.obj["kind"] = JsonVal::make_str("quickfix");
  act.obj["edit"] = std::move(wedit);
  return act;
}

static JsonVal build_code_actions(const LspDoc& doc, int line0) {
  JsonVal arr = JsonVal::make_arr();
  int total_lines = 1;
  for (char c : doc.text) {
    if (c == '\n') ++total_lines;
  }
  for (const auto& d : doc.last_diags) {
    if (d.line0 != line0) continue;
    const std::string& msg = d.message;
    // 1. Unused variable -> prefix with '_'
    const std::string u_pre = "unused variable '";
    if (msg.rfind(u_pre, 0) == 0 && msg.size() > u_pre.size() + 1) {
      std::string vname = msg.substr(u_pre.size(), msg.size() - u_pre.size() - 1);
      arr.arr.push_back(make_quickfix_action("Prefix '" + vname + "' with '_'", doc.uri,
                                             d.line0, d.start_col, d.line0, d.end_col,
                                             "_" + vname));
    }
    // 2. Unreachable code -> remove line
    if (msg == "unreachable code") {
      int el = (d.line0 + 1 < total_lines) ? (d.line0 + 1) : d.line0;
      int ec = (d.line0 + 1 < total_lines) ? 0 : d.end_col;
      arr.arr.push_back(make_quickfix_action("Remove unreachable line", doc.uri,
                                             d.line0, 0, el, ec, ""));
    }
    // 3. Missing stdlib module import
    auto extract_quoted = [&](const std::string& pfx) -> std::string {
      auto p = msg.find(pfx);
      if (p == std::string::npos) return "";
      size_t s = p + pfx.size();
      auto e = msg.find('\'', s);
      if (e == std::string::npos) return "";
      return msg.substr(s, e - s);
    };
    std::string undef = extract_quoted("undefined variable '");
    if (undef.empty()) undef = extract_quoted("unknown module '");
    if (undef.empty()) undef = extract_quoted("undefined variable '");
    if (undef.empty()) undef = extract_quoted("undefined identifier '");
    if (!undef.empty() && is_known_stdlib_mod(undef)) {
      int ins_ln = find_import_insert_line0(doc.text);
      std::string imp = "import " + undef + "\n";
      arr.arr.push_back(make_quickfix_action("Add 'import " + undef + "'",
                                             doc.uri, ins_ln, 0, ins_ln, 0, imp));
    }
  }
  return arr;
}

static void analyze_and_publish(LspDoc& doc) {
  JsonVal diags = JsonVal::make_arr();
  doc.last_diags.clear();
  try {
    LoadedImportInfo imp_info;
    auto prog = std::make_unique<Program>(load_program(doc.path, &imp_info));
    doc.ast = std::move(prog);
    doc.import_info = std::move(imp_info);
    doc.typed.reset();
    monomorphize(*doc.ast);
    doc.typed = std::make_unique<TypedProgram>(typecheck(*doc.ast, false));
    // No fatal errors: run non-fatal AST warnings (unused locals, unreachable code, shadowing)
    collect_doc_warnings(doc, doc.last_diags);
    for (const auto& w : doc.last_diags) {
      diags.arr.push_back(make_diag(w.line0, w.start_col, w.end_col, w.severity, w.message));
    }
  } catch (const diag::Error& e) {
    // If full load failed, try single-file parse so documentSymbol/outline still works.
    if (!doc.ast) {
      try {
        diag::set_source(doc.path, doc.text);
        doc.ast = std::make_unique<Program>(parse(doc.text));
      } catch (...) {
      }
    }
    int line0 = e.line() > 0 ? e.line() - 1 : 0;
    int col0 = e.col() > 0 ? e.col() - 1 : 0;
    std::string msg = e.message();
    bool same_file = e.file().empty() ||
                     norm_path_key(e.file()) == norm_path_key(doc.path);
    if (same_file) {
      int end_col = 0;
      if (e.col() <= 0) {
        int cur_line = 0;
        size_t ls = 0;
        while (cur_line < line0 && ls < doc.text.size()) {
          if (doc.text[ls] == '\n') ++cur_line;
          ++ls;
        }
        size_t le = ls;
        while (le < doc.text.size() && doc.text[le] != '\n' && doc.text[le] != '\r') ++le;
        size_t trimmed_s = ls;
        while (trimmed_s < le && (doc.text[trimmed_s] == ' ' || doc.text[trimmed_s] == '\t')) ++trimmed_s;
        size_t trimmed_e = le;
        while (trimmed_e > trimmed_s && (doc.text[trimmed_e - 1] == ' ' || doc.text[trimmed_e - 1] == '\t')) --trimmed_e;
        col0 = static_cast<int>(trimmed_s - ls);
        end_col = static_cast<int>(trimmed_e - ls);
        if (end_col <= col0) end_col = col0 + 1;
      } else {
        end_col = compute_end_col(doc.text, line0, col0);
      }
      diags.arr.push_back(make_diag(line0, col0, end_col, 1, msg));
      doc.last_diags.push_back({line0, col0, end_col, 1, msg});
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
  publish_diagnostics(doc.uri, std::move(diags));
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
  std::unordered_map<std::string, LspDoc> open_docs;  // uri -> LspDoc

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
      caps.obj["hoverProvider"] = JsonVal::make_bool(true);
      caps.obj["definitionProvider"] = JsonVal::make_bool(true);
      caps.obj["documentSymbolProvider"] = JsonVal::make_bool(true);
      caps.obj["referencesProvider"] = JsonVal::make_bool(true);
      caps.obj["renameProvider"] = JsonVal::make_bool(true);
      caps.obj["codeActionProvider"] = JsonVal::make_bool(true);
      JsonVal comp_opts = JsonVal::make_obj();
      JsonVal comp_trigs = JsonVal::make_arr();
      comp_trigs.arr.push_back(JsonVal::make_str("."));
      comp_opts.obj["triggerCharacters"] = std::move(comp_trigs);
      caps.obj["completionProvider"] = std::move(comp_opts);
      JsonVal sig_opts = JsonVal::make_obj();
      JsonVal sig_trigs = JsonVal::make_arr();
      sig_trigs.arr.push_back(JsonVal::make_str("("));
      sig_trigs.arr.push_back(JsonVal::make_str(","));
      sig_opts.obj["triggerCharacters"] = std::move(sig_trigs);
      caps.obj["signatureHelpProvider"] = std::move(sig_opts);
      JsonVal info = JsonVal::make_obj();
      info.obj["name"] = JsonVal::make_str("mylang-lsp");
      info.obj["version"] = JsonVal::make_str("0.6.0");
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
        LspDoc& doc = open_docs[uri_v->sval];
        doc.uri = uri_v->sval;
        doc.path = p;
        doc.text = text_v->sval;
        set_source_overlay(p, doc.text);
        analyze_and_publish(doc);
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
          LspDoc& doc = open_docs[uri_v->sval];
          doc.uri = uri_v->sval;
          doc.path = p;
          doc.text = text_v->sval;
          set_source_overlay(p, doc.text);
          analyze_and_publish(doc);
        }
      }
    } else if (method == "textDocument/didSave") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      if (uri_v && uri_v->kind == JsonVal::Kind::String) {
        const JsonVal* text_v = params_v ? params_v->get("text") : nullptr;
        auto it = open_docs.find(uri_v->sval);
        if (it != open_docs.end()) {
          if (text_v && text_v->kind == JsonVal::Kind::String) {
            it->second.text = text_v->sval;
            set_source_overlay(it->second.path, it->second.text);
          }
          analyze_and_publish(it->second);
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
    } else if (method == "textDocument/hover") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      const JsonVal* pos_v = params_v ? params_v->get("position") : nullptr;
      if (id_v) {
        JsonVal res = JsonVal::make_null();
        if (uri_v && uri_v->kind == JsonVal::Kind::String && pos_v) {
          auto it = open_docs.find(uri_v->sval);
          if (it != open_docs.end()) {
            const JsonVal* lv = pos_v->get("line");
            const JsonVal* cv = pos_v->get("character");
            int ln0 = (lv && lv->kind == JsonVal::Kind::Int) ? static_cast<int>(lv->ival) : 0;
            int col0 = (cv && cv->kind == JsonVal::Kind::Int) ? static_cast<int>(cv->ival) : 0;
            int sc = col0, ec = col0 + 1;
            std::string htxt = resolve_hover_text(it->second, ln0, col0, sc, ec);
            if (!htxt.empty()) {
              JsonVal contents = JsonVal::make_obj();
              contents.obj["kind"] = JsonVal::make_str("markdown");
              contents.obj["value"] = JsonVal::make_str("```mylang\n" + htxt + "\n```");
              res = JsonVal::make_obj();
              res.obj["contents"] = std::move(contents);
              res.obj["range"] = make_range(ln0, sc, ec);
            }
          }
        }
        send_response(*id_v, std::move(res));
      }
    } else if (method == "textDocument/definition") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      const JsonVal* pos_v = params_v ? params_v->get("position") : nullptr;
      if (id_v) {
        JsonVal res = JsonVal::make_null();
        if (uri_v && uri_v->kind == JsonVal::Kind::String && pos_v) {
          auto it = open_docs.find(uri_v->sval);
          if (it != open_docs.end()) {
            const JsonVal* lv = pos_v->get("line");
            const JsonVal* cv = pos_v->get("character");
            int ln0 = (lv && lv->kind == JsonVal::Kind::Int) ? static_cast<int>(lv->ival) : 0;
            int col0 = (cv && cv->kind == JsonVal::Kind::Int) ? static_cast<int>(cv->ival) : 0;
            fs::path target_file;
            int target_line1 = 1;
            if (resolve_definition(it->second, ln0, col0, target_file, target_line1)) {
              res = make_location(target_file, target_line1);
            }
          }
        }
        send_response(*id_v, std::move(res));
      }
    } else if (method == "textDocument/documentSymbol") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      if (id_v) {
        JsonVal res = JsonVal::make_arr();
        if (uri_v && uri_v->kind == JsonVal::Kind::String) {
          auto it = open_docs.find(uri_v->sval);
          if (it != open_docs.end()) {
            res = build_document_symbols(it->second);
          }
        }
        send_response(*id_v, std::move(res));
      }
    } else if (method == "textDocument/completion") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      const JsonVal* pos_v = params_v ? params_v->get("position") : nullptr;
      if (id_v) {
        JsonVal res = JsonVal::make_arr();
        if (uri_v && uri_v->kind == JsonVal::Kind::String && pos_v) {
          auto it = open_docs.find(uri_v->sval);
          if (it != open_docs.end()) {
            const JsonVal* lv = pos_v->get("line");
            const JsonVal* cv = pos_v->get("character");
            int ln0 = (lv && lv->kind == JsonVal::Kind::Int) ? static_cast<int>(lv->ival) : 0;
            int col0 = (cv && cv->kind == JsonVal::Kind::Int) ? static_cast<int>(cv->ival) : 0;
            res = build_completions(it->second, ln0, col0);
          }
        }
        send_response(*id_v, std::move(res));
      }
    } else if (method == "textDocument/signatureHelp") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      const JsonVal* pos_v = params_v ? params_v->get("position") : nullptr;
      if (id_v) {
        JsonVal res = JsonVal::make_null();
        if (uri_v && uri_v->kind == JsonVal::Kind::String && pos_v) {
          auto it = open_docs.find(uri_v->sval);
          if (it != open_docs.end()) {
            const JsonVal* lv = pos_v->get("line");
            const JsonVal* cv = pos_v->get("character");
            int ln0 = (lv && lv->kind == JsonVal::Kind::Int) ? static_cast<int>(lv->ival) : 0;
            int col0 = (cv && cv->kind == JsonVal::Kind::Int) ? static_cast<int>(cv->ival) : 0;
            res = build_signature_help(it->second, ln0, col0);
          }
        }
        send_response(*id_v, std::move(res));
      }
    } else if (method == "textDocument/references") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      const JsonVal* pos_v = params_v ? params_v->get("position") : nullptr;
      if (id_v) {
        JsonVal res = JsonVal::make_arr();
        if (uri_v && uri_v->kind == JsonVal::Kind::String && pos_v) {
          auto it = open_docs.find(uri_v->sval);
          if (it != open_docs.end()) {
            const JsonVal* lv = pos_v->get("line");
            const JsonVal* cv = pos_v->get("character");
            int ln0 = (lv && lv->kind == JsonVal::Kind::Int) ? static_cast<int>(lv->ival) : 0;
            int col0 = (cv && cv->kind == JsonVal::Kind::Int) ? static_cast<int>(cv->ival) : 0;
            res = build_references(open_docs, it->second, ln0, col0);
          }
        }
        send_response(*id_v, std::move(res));
      }
    } else if (method == "textDocument/rename") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      const JsonVal* pos_v = params_v ? params_v->get("position") : nullptr;
      const JsonVal* nn_v = params_v ? params_v->get("newName") : nullptr;
      if (id_v) {
        JsonVal res = JsonVal::make_null();
        if (uri_v && uri_v->kind == JsonVal::Kind::String && pos_v && nn_v &&
            nn_v->kind == JsonVal::Kind::String) {
          auto it = open_docs.find(uri_v->sval);
          if (it != open_docs.end()) {
            const JsonVal* lv = pos_v->get("line");
            const JsonVal* cv = pos_v->get("character");
            int ln0 = (lv && lv->kind == JsonVal::Kind::Int) ? static_cast<int>(lv->ival) : 0;
            int col0 = (cv && cv->kind == JsonVal::Kind::Int) ? static_cast<int>(cv->ival) : 0;
            res = build_rename(open_docs, it->second, ln0, col0, nn_v->sval);
          }
        }
        send_response(*id_v, std::move(res));
      }
    } else if (method == "textDocument/codeAction") {
      const JsonVal* td = params_v ? params_v->get("textDocument") : nullptr;
      const JsonVal* uri_v = td ? td->get("uri") : nullptr;
      const JsonVal* rng_v = params_v ? params_v->get("range") : nullptr;
      const JsonVal* st_v = rng_v ? rng_v->get("start") : nullptr;
      if (id_v) {
        JsonVal res = JsonVal::make_arr();
        if (uri_v && uri_v->kind == JsonVal::Kind::String && st_v) {
          auto it = open_docs.find(uri_v->sval);
          if (it != open_docs.end()) {
            const JsonVal* lv = st_v->get("line");
            int ln0 = (lv && lv->kind == JsonVal::Kind::Int) ? static_cast<int>(lv->ival) : 0;
            res = build_code_actions(it->second, ln0);
          }
        }
        send_response(*id_v, std::move(res));
      }
    } else if (id_v) {
      send_error(*id_v, -32601, "Method not found: " + method);
    }
  }

  clear_all_source_overlays();
  return shutdown_requested ? 0 : 1;
}
