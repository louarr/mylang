#include "lexer.hpp"
#include "diag.hpp"
#include <cctype>
#include <stdexcept>
#include <unordered_map>

static const std::unordered_map<std::string, TokKind> kKeywords = {
    {"def", TokKind::Def},
    {"fn", TokKind::Fn},
    {"end", TokKind::End},
    {"if", TokKind::If},
    {"elif", TokKind::Elif},
    {"else", TokKind::Else},
    {"while", TokKind::While},
    {"for", TokKind::For},
    {"in", TokKind::In},
    {"return", TokKind::Return},
    {"let", TokKind::Let},
    {"true", TokKind::True},
    {"false", TokKind::False},
    {"and", TokKind::And},
    {"or", TokKind::Or},
    {"not", TokKind::Not},
    {"break", TokKind::Break},
    {"continue", TokKind::Continue},
    {"pass", TokKind::Pass},
    {"struct", TokKind::Struct},
    {"enum", TokKind::Enum},
    {"const", TokKind::Const},
    {"match", TokKind::Match},
    {"case", TokKind::Case},
    {"import", TokKind::Import},
    {"extern", TokKind::Extern},
    {"as", TokKind::As},
    {"link", TokKind::Link},
    {"defer", TokKind::Defer},
};

size_t scan_fstring_expr_end(const std::string& src, size_t start_after_lbrace) {
  struct Frame {
    bool in_string = false;
    char quote = 0;
    bool is_triple = false;
    bool is_raw = false;
    bool is_fstr = false;
    int brace_depth = 0;
  };
  auto is_ident = [](char ch) -> bool {
    unsigned char u = static_cast<unsigned char>(ch);
    return std::isalnum(u) || ch == '_';
  };
  auto is_q = [](char ch) -> bool { return ch == '"' || ch == '\''; };

  std::vector<Frame> stack;
  stack.push_back(Frame{false, 0, false, false, false, 1});
  size_t p = start_after_lbrace;
  const size_t n = src.size();

  while (p < n && !stack.empty()) {
    Frame& top = stack.back();
    if (top.in_string) {
      if (top.is_triple) {
        if (p + 2 < n && src[p] == top.quote && src[p + 1] == top.quote &&
            src[p + 2] == top.quote) {
          p += 3;
          stack.pop_back();
          continue;
        }
      } else {
        if (src[p] == top.quote) {
          ++p;
          stack.pop_back();
          continue;
        }
      }
      if (!top.is_raw && src[p] == '\\' && p + 1 < n) {
        p += 2;
        continue;
      }
      if (top.is_fstr) {
        if (src[p] == '{') {
          if (p + 1 < n && src[p + 1] == '{') {
            p += 2;
            continue;
          }
          ++p;
          stack.push_back(Frame{false, 0, false, false, false, 1});
          continue;
        }
        if (src[p] == '}' && p + 1 < n && src[p + 1] == '}') {
          p += 2;
          continue;
        }
      }
      ++p;
      continue;
    }

    char ch = src[p];
    if (ch == '#') {
      while (p < n && src[p] != '\n') ++p;
      continue;
    }

    bool can_prefix = (p == start_after_lbrace || !is_ident(src[p - 1]));
    bool str_start = false;
    bool is_fstr = false;
    bool is_raw = false;
    size_t prefix_len = 0;
    if (is_q(ch)) {
      str_start = true;
    } else if (can_prefix && (ch == 'f' || ch == 'r') && p + 1 < n &&
               is_q(src[p + 1])) {
      str_start = true;
      is_fstr = (ch == 'f');
      is_raw = (ch == 'r');
      prefix_len = 1;
    } else if (can_prefix &&
               ((ch == 'r' && p + 2 < n && src[p + 1] == 'f') ||
                (ch == 'f' && p + 2 < n && src[p + 1] == 'r')) &&
               is_q(src[p + 2])) {
      str_start = true;
      is_raw = true;
      is_fstr = true;
      prefix_len = 2;
    }

    if (str_start) {
      p += prefix_len;
      char q = src[p];
      bool triple = (p + 2 < n && src[p + 1] == q && src[p + 2] == q);
      p += triple ? 3 : 1;
      stack.push_back(Frame{true, q, triple, is_raw, is_fstr, 0});
      continue;
    }

    if (ch == '{') {
      ++top.brace_depth;
      ++p;
      continue;
    }
    if (ch == '}') {
      --top.brace_depth;
      if (top.brace_depth == 0) {
        stack.pop_back();
        if (stack.empty()) return p;
      }
      ++p;
      continue;
    }
    ++p;
  }
  return std::string::npos;
}

std::vector<Token> lex(const std::string& source) {
  std::vector<Token> tokens;
  size_t i = 0;
  int line = 1, col = 1;

  auto advance = [&](size_t n = 1) {
    for (size_t k = 0; k < n; ++k) {
      if (i < source.size() && source[i] == '\n') {
        ++line;
        col = 1;
      } else {
        ++col;
      }
      ++i;
    }
  };

  auto err = [&](const std::string& msg) { diag::fail(line, col, msg); };

  while (i < source.size()) {
    char c = source[i];
    if (c == ' ' || c == '\t' || c == '\r') {
      advance();
      continue;
    }
    if (c == '#') {
      while (i < source.size() && source[i] != '\n') advance();
      continue;
    }
    if (c == '\n') {
      tokens.push_back({TokKind::Newline, "\\n", line, col});
      advance();
      continue;
    }

    int sl = line, sc = col;

    if (c == '(') {
      tokens.push_back({TokKind::LParen, "(", sl, sc});
      advance();
      continue;
    }
    if (c == ')') {
      tokens.push_back({TokKind::RParen, ")", sl, sc});
      advance();
      continue;
    }
    if (c == '[') {
      tokens.push_back({TokKind::LBracket, "[", sl, sc});
      advance();
      continue;
    }
    if (c == ']') {
      tokens.push_back({TokKind::RBracket, "]", sl, sc});
      advance();
      continue;
    }
    if (c == '{') {
      tokens.push_back({TokKind::LBrace, "{", sl, sc});
      advance();
      continue;
    }
    if (c == '}') {
      tokens.push_back({TokKind::RBrace, "}", sl, sc});
      advance();
      continue;
    }
    if (c == ',') {
      tokens.push_back({TokKind::Comma, ",", sl, sc});
      advance();
      continue;
    }
    if (c == '.') {
      if (i + 2 < source.size() && source[i + 1] == '.' &&
          source[i + 2] == '.') {
        tokens.push_back({TokKind::Ellipsis, "...", sl, sc});
        advance(3);
      } else if (i + 1 < source.size() && source[i + 1] == '.') {
        tokens.push_back({TokKind::DotDot, "..", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Dot, ".", sl, sc});
        advance();
      }
      continue;
    }
    if (c == '+') {
      if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::PlusEq, "+=", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Plus, "+", sl, sc});
        advance();
      }
      continue;
    }
    if (c == '-') {
      if (i + 1 < source.size() && source[i + 1] == '>') {
        tokens.push_back({TokKind::Arrow, "->", sl, sc});
        advance(2);
      } else if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::MinusEq, "-=", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Minus, "-", sl, sc});
        advance();
      }
      continue;
    }
    if (c == ':') {
      tokens.push_back({TokKind::Colon, ":", sl, sc});
      advance();
      continue;
    }
    if (c == '?') {
      tokens.push_back({TokKind::Question, "?", sl, sc});
      advance();
      continue;
    }
    if (c == '*') {
      if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::StarEq, "*=", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Star, "*", sl, sc});
        advance();
      }
      continue;
    }
    if (c == '/') {
      if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::SlashEq, "/=", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Slash, "/", sl, sc});
        advance();
      }
      continue;
    }
    if (c == '%') {
      tokens.push_back({TokKind::Percent, "%", sl, sc});
      advance();
      continue;
    }
    if (c == '=') {
      if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::EqEq, "==", sl, sc});
        advance(2);
      } else if (i + 1 < source.size() && source[i + 1] == '>') {
        tokens.push_back({TokKind::FatArrow, "=>", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Eq, "=", sl, sc});
        advance();
      }
      continue;
    }
    if (c == '!') {
      if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::Neq, "!=", sl, sc});
        advance(2);
      } else
        err("unexpected '!'");
      continue;
    }
    if (c == '&') {
      if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::AmpEq, "&=", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Amp, "&", sl, sc});
        advance();
      }
      continue;
    }
    if (c == '|') {
      if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::PipeEq, "|=", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Pipe, "|", sl, sc});
        advance();
      }
      continue;
    }
    if (c == '^') {
      if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::CaretEq, "^=", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Caret, "^", sl, sc});
        advance();
      }
      continue;
    }
    if (c == '~') {
      tokens.push_back({TokKind::Tilde, "~", sl, sc});
      advance();
      continue;
    }
    if (c == '<') {
      if (i + 2 < source.size() && source[i + 1] == '<' &&
          source[i + 2] == '=') {
        tokens.push_back({TokKind::ShlEq, "<<=", sl, sc});
        advance(3);
      } else if (i + 1 < source.size() && source[i + 1] == '<') {
        tokens.push_back({TokKind::Shl, "<<", sl, sc});
        advance(2);
      } else if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::Lte, "<=", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Lt, "<", sl, sc});
        advance();
      }
      continue;
    }
    if (c == '>') {
      if (i + 2 < source.size() && source[i + 1] == '>' &&
          source[i + 2] == '=') {
        tokens.push_back({TokKind::ShrEq, ">>=", sl, sc});
        advance(3);
      } else if (i + 1 < source.size() && source[i + 1] == '>') {
        tokens.push_back({TokKind::Shr, ">>", sl, sc});
        advance(2);
      } else if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::Gte, ">=", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Gt, ">", sl, sc});
        advance();
      }
      continue;
    }

    auto is_quote_char = [](char ch) { return ch == '"' || ch == '\''; };
    bool str_start = false;
    bool is_raw = false;
    bool is_fstr = false;
    size_t prefix_len = 0;
    if (is_quote_char(c)) {
      str_start = true;
    } else if ((c == 'f' || c == 'r') && i + 1 < source.size() &&
               is_quote_char(source[i + 1])) {
      str_start = true;
      is_fstr = (c == 'f');
      is_raw = (c == 'r');
      prefix_len = 1;
    } else if (((c == 'r' && i + 2 < source.size() && source[i + 1] == 'f') ||
                (c == 'f' && i + 2 < source.size() && source[i + 1] == 'r')) &&
               is_quote_char(source[i + 2])) {
      str_start = true;
      is_raw = true;
      is_fstr = true;
      prefix_len = 2;
    }

    if (str_start) {
      if (prefix_len > 0) advance(prefix_len);
      char quote = source[i];
      bool is_triple = (i + 2 < source.size() && source[i + 1] == quote &&
                        source[i + 2] == quote);
      advance(is_triple ? 3 : 1);

      auto at_close = [&]() -> bool {
        if (is_triple) {
          return i + 2 < source.size() && source[i] == quote &&
                 source[i + 1] == quote && source[i + 2] == quote;
        }
        return i < source.size() && source[i] == quote;
      };

      auto hex_val = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
        if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
        return -1;
      };

      auto append_utf8 = [&](std::string& out, uint32_t cp) {
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
          err("invalid Unicode code point in escape sequence");
        if (cp <= 0x7F) {
          out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
          out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
          out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
          out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
          out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
          out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
          out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
          out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
          out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
          out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
      };

      auto decode_escape = [&](std::string& out) {
        advance();  // consume '\\'
        if (i >= source.size()) err("unterminated escape sequence");
        char e = source[i];
        if (e == 'n') {
          out.push_back('\n');
          advance();
        } else if (e == 'r') {
          out.push_back('\r');
          advance();
        } else if (e == 't') {
          out.push_back('\t');
          advance();
        } else if (e == '0') {
          out.push_back('\0');
          advance();
        } else if (e == 'a') {
          out.push_back('\a');
          advance();
        } else if (e == 'b') {
          out.push_back('\b');
          advance();
        } else if (e == 'f') {
          out.push_back('\f');
          advance();
        } else if (e == 'v') {
          out.push_back('\v');
          advance();
        } else if (e == '\\' || e == '\'' || e == '"') {
          out.push_back(e);
          advance();
        } else if (e == '\n') {
          advance();  // line continuation
        } else if (e == '\r' && i + 1 < source.size() &&
                   source[i + 1] == '\n') {
          advance(2);  // CRLF line continuation
        } else if (e == 'x') {
          advance();
          if (i + 1 >= source.size())
            err("expected two hex digits after '\\x'");
          int h1 = hex_val(source[i]);
          int h2 = hex_val(source[i + 1]);
          if (h1 < 0 || h2 < 0) err("invalid hex digit in '\\x' escape");
          out.push_back(static_cast<char>((h1 << 4) | h2));
          advance(2);
        } else if (e == 'u') {
          advance();
          if (i < source.size() && source[i] == '{') {
            advance();
            uint32_t cp = 0;
            int digits = 0;
            while (i < source.size() && source[i] != '}') {
              int hv = hex_val(source[i]);
              if (hv < 0) err("invalid hex digit in '\\u{...}' escape");
              cp = (cp << 4) | static_cast<uint32_t>(hv);
              ++digits;
              if (digits > 6) err("too many hex digits in '\\u{...}' escape");
              advance();
            }
            if (digits == 0 || i >= source.size() || source[i] != '}')
              err("unterminated '\\u{...}' escape");
            advance();  // consume '}'
            append_utf8(out, cp);
          } else {
            if (i + 3 >= source.size())
              err("expected four hex digits after '\\u'");
            uint32_t cp = 0;
            for (int d = 0; d < 4; ++d) {
              int hv = hex_val(source[i + d]);
              if (hv < 0) err("invalid hex digit in '\\u' escape");
              cp = (cp << 4) | static_cast<uint32_t>(hv);
            }
            advance(4);
            append_utf8(out, cp);
          }
        } else {
          err("unknown escape sequence '\\" + std::string(1, e) + "'");
        }
      };

      std::string buf;
      if (is_fstr) {
        while (i < source.size() && !at_close()) {
          if (!is_triple && (source[i] == '\n' || source[i] == '\r'))
            err("unterminated f-string");
          if (is_triple && source[i] == '\r') {
            if (i + 1 < source.size() && source[i + 1] == '\n')
              advance(2);
            else
              advance();
            buf.push_back('\n');
            continue;
          }
          if (source[i] == '{') {
            if (i + 1 < source.size() && source[i + 1] == '{') {
              buf.push_back('{');
              buf.push_back('{');
              advance(2);
              continue;
            }
            size_t end_pos = scan_fstring_expr_end(source, i + 1);
            if (end_pos == std::string::npos)
              err("unclosed '{' in f-string");
            size_t span = end_pos - i + 1;
            buf.append(source, i, span);
            advance(span);
            continue;
          }
          if (source[i] == '}') {
            if (i + 1 < source.size() && source[i + 1] == '}') {
              buf.push_back('}');
              buf.push_back('}');
              advance(2);
              continue;
            }
            buf.push_back('}');
            advance();
            continue;
          }
          if (!is_raw && source[i] == '\\') {
            decode_escape(buf);
          } else {
            buf.push_back(source[i]);
            advance();
          }
        }
        if (i >= source.size()) err("unterminated f-string");
        advance(is_triple ? 3 : 1);
        tokens.push_back({TokKind::FString, buf, sl, sc});
      } else {
        while (i < source.size() && !at_close()) {
          if (!is_triple && (source[i] == '\n' || source[i] == '\r'))
            err("unterminated string");
          if (is_triple && source[i] == '\r') {
            if (i + 1 < source.size() && source[i + 1] == '\n')
              advance(2);
            else
              advance();
            buf.push_back('\n');
            continue;
          }
          if (!is_raw && source[i] == '\\') {
            decode_escape(buf);
          } else {
            buf.push_back(source[i]);
            advance();
          }
        }
        if (i >= source.size()) err("unterminated string");
        advance(is_triple ? 3 : 1);
        tokens.push_back({TokKind::String, buf, sl, sc});
      }
      continue;
    }

    if (std::isdigit(static_cast<unsigned char>(c))) {
      // Hexadecimal (0x / 0X) and binary (0b / 0B) integer literals
      if (c == '0' && i + 1 < source.size() &&
          (source[i + 1] == 'x' || source[i + 1] == 'X' ||
           source[i + 1] == 'b' || source[i + 1] == 'B')) {
        bool is_hex = (source[i + 1] == 'x' || source[i + 1] == 'X');
        advance(2);
        unsigned long long val = 0;
        int digits = 0;
        while (i < source.size()) {
          char ch = source[i];
          if (ch == '_') {
            advance();
            continue;
          }
          int d = -1;
          if (ch >= '0' && ch <= '9')
            d = ch - '0';
          else if (is_hex && ch >= 'a' && ch <= 'f')
            d = 10 + (ch - 'a');
          else if (is_hex && ch >= 'A' && ch <= 'F')
            d = 10 + (ch - 'A');
          if (d < 0 || (!is_hex && d > 1)) break;
          val = (val << (is_hex ? 4 : 1)) | static_cast<unsigned long long>(d);
          ++digits;
          advance();
        }
        if (digits == 0)
          err(is_hex ? "expected hexadecimal digits after '0x'"
                     : "expected binary digits after '0b'");
        tokens.push_back({TokKind::Int,
                          std::to_string(static_cast<long long>(val)), sl, sc});
        continue;
      }
      std::string num;
      while (i < source.size() &&
             (std::isdigit(static_cast<unsigned char>(source[i])) ||
              source[i] == '_')) {
        if (source[i] != '_') num.push_back(source[i]);
        advance();
      }
      bool is_float = false;
      if (i < source.size() && source[i] == '.' &&
          !(i + 1 < source.size() && source[i + 1] == '.') &&
          i + 1 < source.size() &&
          std::isdigit(static_cast<unsigned char>(source[i + 1]))) {
        is_float = true;
        num.push_back('.');
        advance();
        while (i < source.size() &&
               (std::isdigit(static_cast<unsigned char>(source[i])) ||
                source[i] == '_')) {
          if (source[i] != '_') num.push_back(source[i]);
          advance();
        }
      }
      tokens.push_back({is_float ? TokKind::Float : TokKind::Int, num, sl, sc});
      continue;
    }

    if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
      size_t start = i;
      while (i < source.size() &&
             (std::isalnum(static_cast<unsigned char>(source[i])) ||
              source[i] == '_'))
        advance();
      std::string word = source.substr(start, i - start);
      auto it = kKeywords.find(word);
      TokKind kind = it == kKeywords.end() ? TokKind::Ident : it->second;
      tokens.push_back({kind, word, sl, sc});
      continue;
    }

    err(std::string("unexpected character '") + c + "'");
  }

  tokens.push_back({TokKind::Eof, "", line, col});
  return tokens;
}