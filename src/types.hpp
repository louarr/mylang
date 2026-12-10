#pragma once
#include "ast.hpp"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

enum class TypeKind { Int, Float, Bool, Void, String, Array, Func, Var };

struct Type {
  TypeKind kind = TypeKind::Void;
  int var_id = -1;
  std::shared_ptr<Type> elem;                 // Array
  std::vector<std::shared_ptr<Type>> params;  // Func
  std::shared_ptr<Type> ret;                  // Func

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

struct TypedProgram {
  std::vector<TypedFunc> funcs;
  std::unordered_map<std::string, TypePtr> globals;
};

std::string type_str(const TypePtr& t);
TypedProgram typecheck(Program& program);