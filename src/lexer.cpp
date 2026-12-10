#include "lexer.hpp"
#include "diag.hpp"
#include <cctype>
#include <stdexcept>
#include <unordered_map>

static const std::unordered_map<std::string, TokKind> kKeywords = {
    {"def", TokKind::Def},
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
    {"match", TokKind::Match},
    {"case", TokKind::Case},
    {"import", TokKind::Import},
    {"extern", TokKind::Extern},
    {"as", TokKind::As},
    {"link", TokKind::Link},
    {"defer", TokKind::Defer},
};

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
    if (c == '<') {
      if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::Lte, "<=", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Lt, "<", sl, sc});
        advance();
      }
      continue;
    }
    if (c == '>') {
      if (i + 1 < source.size() && source[i + 1] == '=') {
        tokens.push_back({TokKind::Gte, ">=", sl, sc});
        advance(2);
      } else {
        tokens.push_back({TokKind::Gt, ">", sl, sc});
        advance();
      }
      continue;
    }

    if (c == '"' || c == '\'') {
      char quote = c;
      advance();
      std::string buf;
      while (i < source.size() && source[i] != quote) {
        if (source[i] == '\\' && i + 1 < source.size()) {
          advance();
          char e = source[i];
          if (e == 'n')
            buf.push_back('\n');
          else if (e == 't')
            buf.push_back('\t');
          else if (e == '\\' || e == quote)
            buf.push_back(e);
          else
            buf.push_back(e);
          advance();
        } else {
          buf.push_back(source[i]);
          advance();
        }
      }
      if (i >= source.size()) err("unterminated string");
      advance();
      tokens.push_back({TokKind::String, buf, sl, sc});
      continue;
    }

    if (std::isdigit(static_cast<unsigned char>(c))) {
      size_t start = i;
      while (i < source.size() &&
             std::isdigit(static_cast<unsigned char>(source[i])))
        advance();
      bool is_float = false;
      if (i < source.size() && source[i] == '.' &&
          !(i + 1 < source.size() && source[i + 1] == '.') &&
          i + 1 < source.size() &&
          std::isdigit(static_cast<unsigned char>(source[i + 1]))) {
        is_float = true;
        advance();
        while (i < source.size() &&
               std::isdigit(static_cast<unsigned char>(source[i])))
          advance();
      }
      tokens.push_back({is_float ? TokKind::Float : TokKind::Int,
                        source.substr(start, i - start), sl, sc});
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