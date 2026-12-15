#pragma once
#include <memory>
#include <string>
#include <vector>

struct Expr;
struct Stmt;
struct TypeAnn;
using ExprPtr = std::unique_ptr<Expr>;
using StmtPtr = std::unique_ptr<Stmt>;
using TypeAnnPtr = std::unique_ptr<TypeAnn>;

// Surface type syntax: int | float | bool | str | Name | Name[T, ...] | [T] | {K: V} | fn(T1, T2) -> R
struct TypeAnn {
  std::string name;               // non-empty => named type (int, Point, …)
  std::vector<TypeAnnPtr> type_args;  // non-empty => generic instantiation
  TypeAnnPtr elem;                // set => array of elem
  TypeAnnPtr key;                 // set (with val) => dict {key: val}
  TypeAnnPtr val;
  bool is_func = false;           // true => fn(fn_params...) -> fn_ret
  std::vector<TypeAnnPtr> fn_params;
  TypeAnnPtr fn_ret;              // nullptr => void
};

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
  std::vector<std::string> arg_names;  // empty if all positional; else parallel to args
};
struct Index : Expr {
  ExprPtr base;
  ExprPtr index;
};
struct Slice : Expr {
  ExprPtr base;
  ExprPtr start;     // optional (nullptr => 0)
  ExprPtr end_excl;  // optional (nullptr => len)
};
struct FieldGet : Expr {
  ExprPtr base;
  std::string field;
};
struct TryExpr : Expr {
  ExprPtr operand;
};
struct GenericInst : Expr {
  ExprPtr base;
  std::vector<TypeAnnPtr> type_args;
};
struct ArrayLit : Expr {
  std::vector<ExprPtr> elems;
};
struct DictLit : Expr {
  std::vector<std::pair<ExprPtr, ExprPtr>> entries;
};
struct ParamDef {
  std::string name;
  TypeAnnPtr ann;
  ExprPtr default_val;  // optional default value expression
  bool is_mut = false;  // true for `mut x: T` / `mut self`
};

struct Lambda : Expr {
  std::vector<ParamDef> params;
  TypeAnnPtr ret_ann;  // optional
  std::vector<StmtPtr> body;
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
  TypeAnnPtr ann;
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
struct FieldAssign : Stmt {
  ExprPtr base;
  std::string field;
  ExprPtr value;
};
struct AugAssign : Stmt {
  std::string name;
  std::string op;  // "+", "-", "*", "/"
  ExprPtr value;
};
struct Return : Stmt {
  ExprPtr value;  // optional
};
struct Pass : Stmt {};
struct Break : Stmt {};
struct Continue : Stmt {};
struct Defer : Stmt {
  StmtPtr stmt;
};
struct If : Stmt {
  ExprPtr cond;
  std::vector<StmtPtr> then_body;
  std::vector<std::pair<ExprPtr, std::vector<StmtPtr>>> elifs;
  std::vector<StmtPtr> else_body;  // empty if none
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

enum class PatternKind {
  Wildcard,  // _
  Int,       // 42 or -1
  Bool,      // true / false
  String,    // "abc"
  Variant    // Enum.Variant or mod.Enum.Variant or Enum.Variant(a, b)
};

struct Pattern {
  PatternKind kind = PatternKind::Wildcard;
  int line = 0;
  long long int_val = 0;
  bool bool_val = false;
  std::string str_val;
  std::string enum_name;
  std::vector<TypeAnnPtr> enum_type_args;
  std::string variant_name;
  std::vector<std::string> bindings;
};

struct MatchArm {
  Pattern pat;
  std::vector<StmtPtr> body;
  int line = 0;
};

struct Match : Stmt {
  ExprPtr scrutinee;
  std::vector<MatchArm> arms;
};

struct VariantDef {
  std::string name;
  std::vector<TypeAnnPtr> fields;
  int line = 0;
};

struct EnumDef {
  std::string name;
  std::vector<std::string> type_params;
  std::vector<std::vector<std::string>> type_bounds;  // parallel to type_params
  std::vector<VariantDef> variants;
  int line = 0;
  bool is_private = false;
  std::string source_file;
};

struct FieldDef {
  std::string name;
  TypeAnnPtr ann;
  ExprPtr default_val;  // optional default value expression
  int line = 0;
};

struct StructDef {
  std::string name;
  std::vector<std::string> type_params;
  std::vector<std::vector<std::string>> type_bounds;  // parallel to type_params
  std::vector<FieldDef> fields;
  int line = 0;
  bool is_private = false;
  std::string source_file;
};

struct InterfaceMethodSig {
  std::string name;
  std::vector<ParamDef> params;
  TypeAnnPtr ret_ann;  // nullptr => void
  int line = 0;
};

struct InterfaceDef {
  std::string name;
  std::vector<InterfaceMethodSig> methods;
  int line = 0;
  bool is_private = false;
  std::string source_file;
};

struct ImplCheck {
  std::string iface_name;
  std::string target_type;
  std::vector<std::string> type_params;
  int line = 0;
  std::string source_file;
};

struct FunctionDef {
  std::string name;
  std::string recv_type;  // non-empty for methods: Type in def Type[T].m(self)
  std::vector<std::string> type_params;
  std::vector<std::vector<std::string>> type_bounds;  // parallel to type_params
  std::vector<ParamDef> params;
  TypeAnnPtr ret_ann;
  std::vector<StmtPtr> body;
  int line = 0;
  bool is_extern = false;
  bool is_dyn = false;
  bool is_variadic = false;
  bool is_private = false;
  std::string abi_name;  // C/LLVM symbol; if empty, use name
  std::string source_file;
};

enum class ImportMode { Flat, Qualified, Selective };

struct SelectiveItem {
  std::string orig;
  std::string alias;  // empty => same as orig
};

struct ImportDecl {
  std::string spec;  // e.g. lib.math, math, or path from string literal
  ImportMode mode = ImportMode::Flat;
  bool path_literal = false;  // true when spec came from import "..."
  bool is_pub = false;        // true when prefixed with 'pub' (re-export)
  std::string alias;          // non-empty for `import lib.str as s`
  std::vector<SelectiveItem> selective;  // for `from lib.path import a, b as c`
};

struct ConstDef {
  std::string name;
  TypeAnnPtr ann;
  ExprPtr value;
  int line = 0;
  bool is_private = false;
  std::string source_file;
};

struct Program {
  std::vector<ImportDecl> imports;
  std::vector<std::string> links;  // linker inputs from link "..."
  std::vector<StructDef> structs;
  std::vector<EnumDef> enums;
  std::vector<InterfaceDef> interfaces;
  std::vector<ImplCheck> impl_checks;
  std::vector<ConstDef> consts;
  std::vector<FunctionDef> funcs;
};