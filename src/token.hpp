#pragma once
#include <string>

enum class TokKind {
  Eof,
  Newline,
  Ident,
  Int,
  Float,
  String,
  FString,
  Def,
  Fn,
  End,
  If,
  Elif,
  Else,
  While,
  For,
  In,
  Return,
  Let,
  True,
  False,
  And,
  Or,
  Not,
  Break,
  Continue,
  Pass,
  Struct,
  Enum,
  Const,
  Match,
  Case,
  Import,
  Extern,
  As,
  Link,
  Defer,
  LParen,
  RParen,
  LBracket,
  RBracket,
  LBrace,
  RBrace,
  Comma,
  Dot,
  DotDot,
  Ellipsis,
  Arrow,
  FatArrow,
  Colon,
  Question,
  Eq,
  PlusEq,
  MinusEq,
  StarEq,
  SlashEq,
  AmpEq,
  PipeEq,
  CaretEq,
  ShlEq,
  ShrEq,
  Plus,
  Minus,
  Star,
  Slash,
  Percent,
  Amp,
  Pipe,
  Caret,
  Tilde,
  Shl,
  Shr,
  EqEq,
  Neq,
  Lt,
  Gt,
  Lte,
  Gte,
};

struct Token {
  TokKind kind{};
  std::string value;
  int line = 1;
  int col = 1;
};

inline const char* tok_name(TokKind k) {
  switch (k) {
    case TokKind::Eof: return "EOF";
    case TokKind::Newline: return "NEWLINE";
    case TokKind::Ident: return "IDENT";
    case TokKind::Int: return "INT";
    case TokKind::Float: return "FLOAT";
    case TokKind::String: return "STRING";
    case TokKind::FString: return "FSTRING";
    case TokKind::Def: return "def";
    case TokKind::Fn: return "fn";
    case TokKind::End: return "end";
    case TokKind::If: return "if";
    case TokKind::Elif: return "elif";
    case TokKind::Else: return "else";
    case TokKind::While: return "while";
    case TokKind::For: return "for";
    case TokKind::In: return "in";
    case TokKind::Return: return "return";
    case TokKind::Let: return "let";
    case TokKind::True: return "true";
    case TokKind::False: return "false";
    case TokKind::And: return "and";
    case TokKind::Or: return "or";
    case TokKind::Not: return "not";
    case TokKind::Break: return "break";
    case TokKind::Continue: return "continue";
    case TokKind::Pass: return "pass";
    case TokKind::Struct: return "struct";
    case TokKind::Enum: return "enum";
    case TokKind::Const: return "const";
    case TokKind::Match: return "match";
    case TokKind::Case: return "case";
    case TokKind::Import: return "import";
    case TokKind::Extern: return "extern";
    case TokKind::As: return "as";
    case TokKind::Link: return "link";
    case TokKind::Defer: return "defer";
    case TokKind::Ellipsis: return "...";
    case TokKind::FatArrow: return "=>";
    case TokKind::Question: return "?";
    default: return "?";
  }
}