#pragma once
#include <memory>
#include <string>
#include <vector>

struct Expr;
struct Stmt;
using ExprPtr = std::unique_ptr<Expr>;
using StmtPtr = std::unique_ptr<Stmt>;

struct Expr {
  int line = 0;
  virtual ~Expr() = default;
};

struct IntLit : Expr {
  long long value = 0;
};
struct FloatLit : Expr {
  double value = 0;
};
struct BoolLit : Expr {
  bool value = false;
};
struct StringLit : Expr {
  std::string value;
};
struct Name : Expr {
  std::string id;
};
struct UnaryOp : Expr {
  std::string op;
  ExprPtr operand;
};
struct BinOp : Expr {
  std::string op;
  ExprPtr left, right;
};
struct Call : Expr {
  ExprPtr func;
  std::vector<ExprPtr> args;
};
struct Index : Expr {
  ExprPtr base;
  ExprPtr index;
};
struct ArrayLit : Expr {
  std::vector<ExprPtr> elems;
};
struct Range : Expr {
  ExprPtr start;
  ExprPtr end_excl;
};

struct Stmt {
  int line = 0;
  virtual ~Stmt() = default;
};

struct ExprStmt : Stmt {
  ExprPtr expr;
};
struct Let : Stmt {
  std::string name;
  ExprPtr value;
};
struct Assign : Stmt {
  std::string name;
  ExprPtr value;
};
struct IndexAssign : Stmt {
  ExprPtr base;
  ExprPtr index;
  ExprPtr value;
};
struct AugAssign : Stmt {
  std::string name;
  std::string op; // "+", "-", "*", "/"
  ExprPtr value;
};
struct Return : Stmt {
  ExprPtr value; // optional
};
struct Pass : Stmt {};
struct Break : Stmt {};
struct Continue : Stmt {};
struct If : Stmt {
  ExprPtr cond;
  std::vector<StmtPtr> then_body;
  std::vector<std::pair<ExprPtr, std::vector<StmtPtr>>> elifs;
  std::vector<StmtPtr> else_body; // empty if none
  bool has_else = false;
};
struct While : Stmt {
  ExprPtr cond;
  std::vector<StmtPtr> body;
};
struct For : Stmt {
  std::string var;
  ExprPtr iterable;  // Range (lo..hi) or array expression
  std::vector<StmtPtr> body;
};

struct FunctionDef {
  std::string name;
  std::vector<std::string> params;
  std::vector<StmtPtr> body;
  int line = 0;
};

struct Program {
  std::vector<FunctionDef> funcs;
};