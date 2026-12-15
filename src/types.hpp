#pragma once
#include "ast.hpp"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

enum class TypeKind {
  Int,
  I64,
  U8,
  Usize,
  Float,
  Bool,
  Void,
  String,
  Ptr,
  Array,
  Map,
  Struct,
  Enum,
  Func,
  Var
};

struct Type {
  TypeKind kind = TypeKind::Void;
  int var_id = -1;
  std::shared_ptr<Type> elem;                 // Array
  std::shared_ptr<Type> key;                  // Map
  std::shared_ptr<Type> val;                  // Map
  std::string struct_name;                    // Struct
  std::vector<std::string> field_names;       // Struct
  std::vector<std::shared_ptr<Type>> fields;  // Struct field types
  std::vector<const Expr*> field_defaults;    // Struct optional default exprs
  std::string enum_name;                      // Enum
  std::vector<std::string> variant_names;     // Enum
  std::vector<std::vector<std::shared_ptr<Type>>> variant_fields;  // Enum
  std::vector<std::shared_ptr<Type>> params;  // Func
  std::vector<std::string> param_names;       // Func (optional parameter names)
  std::vector<const Expr*> param_defaults;    // Func optional default exprs
  std::vector<bool> param_mut;                // Func parallel mut-by-ref flags
  std::string def_mod_prefix;                 // Defining module prefix for defaults
  std::shared_ptr<Type> ret;                  // Func
  bool is_variadic = false;                   // Func (extern only)
  bool is_dyn = false;                        // Func (extern dyn def)

  static std::shared_ptr<Type> make(TypeKind k) {
    auto t = std::make_shared<Type>();
    t->kind = k;
    return t;
  }
};

using TypePtr = std::shared_ptr<Type>;

struct TypedFunc {
  FunctionDef* def = nullptr;
  TypePtr type;
};

struct TypedStruct {
  StructDef* def = nullptr;
  TypePtr type;
};

struct TypedEnum {
  EnumDef* def = nullptr;
  TypePtr type;
};

struct TypedConst {
  ConstDef* def = nullptr;
  TypePtr type;
};

struct LambdaInfo {
  TypePtr type;
  std::vector<std::pair<std::string, TypePtr>> captures;
};

struct TypedProgram {
  std::vector<TypedStruct> structs;
  std::vector<TypedEnum> enums;
  std::vector<TypedConst> consts;
  std::vector<TypedFunc> funcs;
  std::unordered_map<std::string, TypePtr> globals;
  std::unordered_map<std::string, TypePtr> struct_types;
  std::unordered_map<std::string, TypePtr> enum_types;
  std::unordered_map<std::string, TypePtr> const_types;
  std::unordered_map<const Lambda*, LambdaInfo> lambda_info;
};

std::string type_str(const TypePtr& t);
TypedProgram typecheck(Program& program, bool require_main = true);