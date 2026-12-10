#include "types.hpp"
#include "diag.hpp"
#include <stdexcept>
#include <unordered_set>

namespace {

[[noreturn]] void type_error(int line, const std::string& msg) {
  diag::fail(line > 0 ? line : 0, 0, msg);
}

bool ffi_scalar_type(const TypePtr& t) {
  return t->kind == TypeKind::Int || t->kind == TypeKind::Float ||
         t->kind == TypeKind::Bool || t->kind == TypeKind::String ||
         t->kind == TypeKind::Ptr;
}

bool ffi_extern_ret_type(const TypePtr& t) {
  return ffi_scalar_type(t) || t->kind == TypeKind::Void;
}

const std::unordered_set<std::string>& compiler_reserved_syms() {
  static const std::unordered_set<std::string> k = {
      "printf",   "strlen",    "strcmp",    "exit",     "snprintf", "atoi",
      "mylang_dlopen", "mylang_dlsym",
      "mylang_dlclose", "mylang_ffie_null_abort", "print", "len", "assert",
      "str",      "int",      "dlopen",      "dlsym",     "dlclose",
      "is_null",  "raw_call0", "raw_call0v", "raw_call1", "raw_call1s",
      "raw_call1f", "raw_call2", "raw_call3", "raw_call4", "raw_call4isss",
      "raw_call0p", "raw_call1p", "raw_call1pp", "raw_call1v", "raw_call2pp",
      "raw_call2pi", "raw_call2ip", "raw_call2ss", "raw_call2sp", "raw_call2ff",
      "raw_call3ppi", "raw_call3ipi", "ptr_to_int", "int_to_ptr", "ptr_to_usize",
      "usize_to_ptr", "main"};
  return k;
}

std::string callee_name(Expr* func) {
  if (auto* fname = dynamic_cast<Name*>(func)) return fname->id;
  if (auto* fg = dynamic_cast<FieldGet*>(func)) {
    if (auto* nm = dynamic_cast<Name*>(fg->base.get()))
      return nm->id + "." + fg->field;
  }
  return {};
}

class Infer {
 public:
  TypePtr fresh() {
    auto t = Type::make(TypeKind::Var);
    t->var_id = next_++;
    return t;
  }

  TypePtr resolve(TypePtr t) {
    while (t && t->kind == TypeKind::Var) {
      auto it = subst_.find(t->var_id);
      if (it == subst_.end()) break;
      t = it->second;
    }
    if (!t) return t;
    if (t->kind == TypeKind::Array) {
      auto out = Type::make(TypeKind::Array);
      out->elem = resolve(t->elem);
      return out;
    }
    if (t->kind == TypeKind::Struct) {
      auto out = Type::make(TypeKind::Struct);
      out->struct_name = t->struct_name;
      out->field_names = t->field_names;
      for (auto& f : t->fields) out->fields.push_back(resolve(f));
      return out;
    }
    if (t->kind == TypeKind::Func) {
      auto out = Type::make(TypeKind::Func);
      for (auto& p : t->params) out->params.push_back(resolve(p));
      out->ret = resolve(t->ret);
      return out;
    }
    return t;
  }

  bool occurs(int id, TypePtr t) {
    t = resolve(t);
    if (t->kind == TypeKind::Var) return t->var_id == id;
    if (t->kind == TypeKind::Array) return occurs(id, t->elem);
    if (t->kind == TypeKind::Struct) {
      for (auto& f : t->fields)
        if (occurs(id, f)) return true;
      return false;
    }
    if (t->kind == TypeKind::Func) {
      for (auto& p : t->params)
        if (occurs(id, p)) return true;
      return occurs(id, t->ret);
    }
    return false;
  }

  void unify(TypePtr a, TypePtr b) {
    a = resolve(a);
    b = resolve(b);
    if (a->kind == TypeKind::Var) {
      bind(a->var_id, b);
      return;
    }
    if (b->kind == TypeKind::Var) {
      bind(b->var_id, a);
      return;
    }
    if (a->kind != b->kind)
      type_error(0, "type mismatch: " + type_str(a) + " vs " +
                               type_str(b));
    if (a->kind == TypeKind::Array) unify(a->elem, b->elem);
    if (a->kind == TypeKind::Struct) {
      if (a->struct_name != b->struct_name)
        type_error(0, "struct type mismatch: " + a->struct_name +
                                 " vs " + b->struct_name);
      if (a->fields.size() != b->fields.size())
        type_error(0, "struct field count mismatch");
      for (size_t i = 0; i < a->fields.size(); ++i)
        unify(a->fields[i], b->fields[i]);
    }
    if (a->kind == TypeKind::Func) {
      if (a->params.size() != b->params.size())
        type_error(0, "function arity mismatch");
      for (size_t i = 0; i < a->params.size(); ++i)
        unify(a->params[i], b->params[i]);
      unify(a->ret, b->ret);
    }
  }

  void check_usize_arg(TypePtr actual, int line) {
    auto r = resolve(actual);
    if (r->kind == TypeKind::Var) {
      unify(actual, Type::make(TypeKind::Usize));
      return;
    }
    if (r->kind == TypeKind::Usize || r->kind == TypeKind::Int) return;
    type_error(line, "type mismatch: " + type_str(r) + " vs usize");
  }

  std::unordered_map<std::string, TypePtr> struct_types;

  TypePtr resolve_ann(const TypeAnn* a) {
    if (!a) return fresh();
    if (a->elem) {
      auto arr = Type::make(TypeKind::Array);
      arr->elem = resolve_ann(a->elem.get());
      return arr;
    }
    if (a->name == "int") return Type::make(TypeKind::Int);
    if (a->name == "usize") return Type::make(TypeKind::Usize);
    if (a->name == "float") return Type::make(TypeKind::Float);
    if (a->name == "bool") return Type::make(TypeKind::Bool);
    if (a->name == "str") return Type::make(TypeKind::String);
    if (a->name == "ptr") return Type::make(TypeKind::Ptr);
    if (a->name == "void") return Type::make(TypeKind::Void);
    auto it = struct_types.find(a->name);
    if (it != struct_types.end()) return resolve(it->second);
    type_error(0, "unknown type '" + a->name + "'");
  }

  TypePtr infer_expr(std::unordered_map<std::string, TypePtr>& env, Expr* e) {
    if (auto* n = dynamic_cast<IntLit*>(e)) {
      (void)n;
      return Type::make(TypeKind::Int);
    }
    if (auto* n = dynamic_cast<FloatLit*>(e)) {
      (void)n;
      return Type::make(TypeKind::Float);
    }
    if (auto* n = dynamic_cast<BoolLit*>(e)) {
      (void)n;
      return Type::make(TypeKind::Bool);
    }
    if (auto* n = dynamic_cast<StringLit*>(e)) {
      (void)n;
      return Type::make(TypeKind::String);
    }
    if (auto* n = dynamic_cast<Name*>(e)) {
      auto it = env.find(n->id);
      if (it == env.end())
        type_error(n->line, "undefined variable '" + n->id + "'");
      return it->second;
    }
    if (auto* u = dynamic_cast<UnaryOp*>(e)) {
      if (u->op == "not") {
        unify(infer_expr(env, u->operand.get()), Type::make(TypeKind::Bool));
        return Type::make(TypeKind::Bool);
      }
      if (u->op == "-") {
        auto t = infer_expr(env, u->operand.get());
        auto r = resolve(t);
        if (r->kind == TypeKind::Float || r->kind == TypeKind::Var) {
          if (r->kind == TypeKind::Var) unify(t, Type::make(TypeKind::Int));
          r = resolve(t);
        }
        if (r->kind == TypeKind::Float) return Type::make(TypeKind::Float);
        unify(t, Type::make(TypeKind::Int));
        return Type::make(TypeKind::Int);
      }
    }
    if (auto* b = dynamic_cast<BinOp*>(e)) {
      if (b->op == "and" || b->op == "or") {
        unify(infer_expr(env, b->left.get()), Type::make(TypeKind::Bool));
        unify(infer_expr(env, b->right.get()), Type::make(TypeKind::Bool));
        return Type::make(TypeKind::Bool);
      }
      auto lt = infer_expr(env, b->left.get());
      auto rt = infer_expr(env, b->right.get());
      auto la0 = resolve(lt);
      auto ra0 = resolve(rt);
      // string concat
      if (b->op == "+") {
        if (la0->kind == TypeKind::String || ra0->kind == TypeKind::String) {
          unify(lt, Type::make(TypeKind::String));
          unify(rt, Type::make(TypeKind::String));
          return Type::make(TypeKind::String);
        }
      }
      // string equality
      if ((b->op == "==" || b->op == "!=") &&
          (la0->kind == TypeKind::String || ra0->kind == TypeKind::String)) {
        unify(lt, Type::make(TypeKind::String));
        unify(rt, Type::make(TypeKind::String));
        return Type::make(TypeKind::Bool);
      }
      auto num = fresh();
      unify(lt, num);
      unify(rt, num);
      auto shared = resolve(num);
      if (shared->kind == TypeKind::Var) {
        unify(num, Type::make(TypeKind::Int));
        shared = resolve(num);
      }
      if (shared->kind != TypeKind::Int && shared->kind != TypeKind::Float)
        type_error(b->line, "invalid operands for " + b->op);
      if (b->op == "==" || b->op == "!=" || b->op == "<" || b->op == ">" ||
          b->op == "<=" || b->op == ">=")
        return Type::make(TypeKind::Bool);
      if (b->op == "+" || b->op == "-" || b->op == "*" || b->op == "/" ||
          b->op == "%") {
        if (b->op == "%" && shared->kind != TypeKind::Int)
          type_error(b->line, "% requires int");
        return shared->kind == TypeKind::Float ? Type::make(TypeKind::Float)
                                               : Type::make(TypeKind::Int);
      }
      type_error(b->line, "unknown operator " + b->op);
    }
    if (auto* c = dynamic_cast<Call*>(e)) {
      std::string qname = callee_name(c->func.get());
      if (qname.empty())
        type_error(c->line, "only direct calls supported");
      if (qname == "is_null") {
        if (c->args.size() != 1)
          type_error(c->line, "is_null expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Bool);
      }
      if (qname == "ptr_to_int") {
        if (c->args.size() != 1)
          type_error(c->line, "ptr_to_int expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Int);
      }
      if (qname == "int_to_ptr") {
        if (c->args.size() != 1)
          type_error(c->line, "int_to_ptr expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Int));
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "ptr_to_usize") {
        if (c->args.size() != 1)
          type_error(c->line, "ptr_to_usize expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Usize);
      }
      if (qname == "usize_to_ptr") {
        if (c->args.size() != 1)
          type_error(c->line, "usize_to_ptr expects one argument");
        check_usize_arg(infer_expr(env, c->args[0].get()), c->line);
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "dlopen") {
        if (c->args.size() != 1)
          type_error(c->line, "dlopen expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::String));
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "dlsym") {
        if (c->args.size() != 2)
          type_error(c->line, "dlsym expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::String));
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "dlclose") {
        if (c->args.size() != 1)
          type_error(c->line, "dlclose expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call0") {
        if (c->args.size() != 1)
          type_error(c->line, "raw_call0 expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call1") {
        if (c->args.size() != 2)
          type_error(c->line, "raw_call1 expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Int));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call1f") {
        if (c->args.size() != 2)
          type_error(c->line, "raw_call1f expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Float));
        return Type::make(TypeKind::Float);
      }
      if (qname == "raw_call1s") {
        if (c->args.size() != 2)
          type_error(c->line, "raw_call1s expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::String));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call2") {
        if (c->args.size() != 3)
          type_error(c->line, "raw_call2 expects three arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Int));
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::Int));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call3") {
        if (c->args.size() != 4)
          type_error(c->line, "raw_call3 expects four arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        for (size_t i = 1; i < 4; ++i)
          unify(infer_expr(env, c->args[i].get()), Type::make(TypeKind::Int));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call4") {
        if (c->args.size() != 5)
          type_error(c->line, "raw_call4 expects five arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        for (size_t i = 1; i < 5; ++i)
          unify(infer_expr(env, c->args[i].get()), Type::make(TypeKind::Int));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call4isss") {
        if (c->args.size() != 5)
          type_error(c->line, "raw_call4isss expects five arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Int));
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::String));
        unify(infer_expr(env, c->args[3].get()), Type::make(TypeKind::String));
        unify(infer_expr(env, c->args[4].get()), Type::make(TypeKind::Int));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call0v") {
        if (c->args.size() != 1)
          type_error(c->line, "raw_call0v expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Void);
      }
      if (qname == "raw_call0p") {
        if (c->args.size() != 1)
          type_error(c->line, "raw_call0p expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "raw_call1p") {
        if (c->args.size() != 2)
          type_error(c->line, "raw_call1p expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        check_usize_arg(infer_expr(env, c->args[1].get()), c->line);
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "raw_call1pp") {
        if (c->args.size() != 2)
          type_error(c->line, "raw_call1pp expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "raw_call2pp") {
        if (c->args.size() != 3)
          type_error(c->line, "raw_call2pp expects three arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call1v") {
        if (c->args.size() != 2)
          type_error(c->line, "raw_call1v expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Void);
      }
      if (qname == "raw_call2pi") {
        if (c->args.size() != 3)
          type_error(c->line, "raw_call2pi expects three arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::Int));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call2ip") {
        if (c->args.size() != 3)
          type_error(c->line, "raw_call2ip expects three arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Int));
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call2ss") {
        if (c->args.size() != 3)
          type_error(c->line, "raw_call2ss expects three arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::String));
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::String));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call2sp") {
        if (c->args.size() != 3)
          type_error(c->line, "raw_call2sp expects three arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::String));
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::Ptr));
        return Type::make(TypeKind::Int);
      }
      if (qname == "raw_call2ff") {
        if (c->args.size() != 3)
          type_error(c->line, "raw_call2ff expects three arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Float));
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::Float));
        return Type::make(TypeKind::Float);
      }
      if (qname == "raw_call3ppi") {
        if (c->args.size() != 4)
          type_error(c->line, "raw_call3ppi expects four arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::Ptr));
        check_usize_arg(infer_expr(env, c->args[3].get()), c->line);
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "raw_call3ipi") {
        if (c->args.size() != 4)
          type_error(c->line, "raw_call3ipi expects four arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Int));
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::Ptr));
        unify(infer_expr(env, c->args[3].get()), Type::make(TypeKind::Int));
        return Type::make(TypeKind::Int);
      }
      if (qname == "print") {
        if (c->args.size() != 1)
          type_error(c->line, "print expects one argument");
        auto at = resolve(infer_expr(env, c->args[0].get()));
        if (at->kind == TypeKind::Var) {
          unify(at, Type::make(TypeKind::Int));
          at = resolve(at);
        }
        if (at->kind != TypeKind::Int && at->kind != TypeKind::Float &&
            at->kind != TypeKind::Bool && at->kind != TypeKind::String)
          type_error(c->line, "print unsupported type");
        return Type::make(TypeKind::Void);
      }
      if (qname == "len") {
        if (c->args.size() != 1)
          type_error(c->line, "len expects one argument");
        auto t = infer_expr(env, c->args[0].get());
        auto arr = Type::make(TypeKind::Array);
        arr->elem = fresh();
        unify(t, arr);
        return Type::make(TypeKind::Int);
      }
      if (qname == "assert") {
        if (c->args.size() != 1)
          type_error(c->line, "assert expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Bool));
        return Type::make(TypeKind::Void);
      }
      if (qname == "str") {
        if (c->args.size() != 1)
          type_error(c->line, "str expects one argument");
        auto at = resolve(infer_expr(env, c->args[0].get()));
        if (at->kind != TypeKind::Int && at->kind != TypeKind::Bool &&
            at->kind != TypeKind::Float)
          type_error(c->line, "str expects int, float, or bool");
        return Type::make(TypeKind::String);
      }
      if (qname == "int") {
        if (c->args.size() != 1)
          type_error(c->line, "int expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::String));
        return Type::make(TypeKind::Int);
      }
      auto sit = struct_types.find(qname);
      if (sit != struct_types.end()) {
        auto st = resolve(sit->second);
        if (c->args.size() != st->fields.size())
          type_error(c->line, "wrong arity constructing '" + qname + "'");
        for (size_t i = 0; i < c->args.size(); ++i)
          unify(infer_expr(env, c->args[i].get()), st->fields[i]);
        return resolve(st);
      }
      auto it = env.find(qname);
      if (it == env.end())
        type_error(c->line, "undefined function '" + qname + "'");
      auto ft = resolve(it->second);
      if (ft->kind != TypeKind::Func)
        type_error(c->line, "'" + qname + "' is not callable");
      if (ft->params.size() != c->args.size())
        type_error(c->line, "wrong arity calling '" + qname + "'");
      for (size_t i = 0; i < c->args.size(); ++i) {
        auto at = infer_expr(env, c->args[i].get());
        auto pt = resolve(ft->params[i]);
        if (pt->kind == TypeKind::Usize)
          check_usize_arg(at, c->line);
        else
          unify(at, ft->params[i]);
      }
      return resolve(ft->ret);
    }
    if (auto* fg = dynamic_cast<FieldGet*>(e)) {
      auto base_t = infer_expr(env, fg->base.get());
      auto bt = resolve(base_t);
      if (bt->kind == TypeKind::Var) {
        TypePtr match;
        for (auto& [sname, st0] : struct_types) {
          (void)sname;
          auto st = resolve(st0);
          for (auto& fname : st->field_names) {
            if (fname != fg->field) continue;
            if (match && match->struct_name != st->struct_name)
              type_error(fg->line, "ambiguous field '" + fg->field +
                                    "' — annotate or use a concrete struct value");
            match = st;
          }
        }
        if (!match)
          type_error(fg->line, "unknown field '" + fg->field + "'");
        unify(base_t, match);
        bt = resolve(base_t);
      }
      if (bt->kind != TypeKind::Struct)
        type_error(fg->line, "field access on non-struct");
      for (size_t i = 0; i < bt->field_names.size(); ++i) {
        if (bt->field_names[i] == fg->field) return resolve(bt->fields[i]);
      }
      type_error(fg->line, "unknown field '" + fg->field + "' on " +
                                      bt->struct_name);
    }
    if (auto* ix = dynamic_cast<Index*>(e)) {
      auto bt = infer_expr(env, ix->base.get());
      auto it = infer_expr(env, ix->index.get());
      unify(it, Type::make(TypeKind::Int));
      auto arr = Type::make(TypeKind::Array);
      arr->elem = fresh();
      unify(bt, arr);
      return resolve(arr->elem);
    }
    if (auto* a = dynamic_cast<ArrayLit*>(e)) {
      auto elem = fresh();
      for (auto& el : a->elems) unify(infer_expr(env, el.get()), elem);
      if (a->elems.empty()) unify(elem, Type::make(TypeKind::Int));
      auto arr = Type::make(TypeKind::Array);
      arr->elem = resolve(elem);
      return arr;
    }
    if (auto* r = dynamic_cast<Range*>(e)) {
      unify(infer_expr(env, r->start.get()), Type::make(TypeKind::Int));
      unify(infer_expr(env, r->end_excl.get()), Type::make(TypeKind::Int));
      return Type::make(TypeKind::Int);  // not used as value
    }
    type_error(e->line, "unknown expression");
  }

  void check_stmt(std::unordered_map<std::string, TypePtr>& env, Stmt* s,
                  TypePtr ret, bool in_loop) {
    const int sl = s->line;
    if (dynamic_cast<Pass*>(s)) return;
    if (dynamic_cast<Break*>(s) || dynamic_cast<Continue*>(s)) {
      if (!in_loop) type_error(sl, "break/continue outside loop");
      return;
    }
    if (auto* e = dynamic_cast<ExprStmt*>(s)) {
      infer_expr(env, e->expr.get());
      return;
    }
    if (auto* l = dynamic_cast<Let*>(s)) {
      if (l->ann) {
        auto want = resolve_ann(l->ann.get());
        unify(want, infer_expr(env, l->value.get()));
        env[l->name] = resolve(want);
      } else {
        env[l->name] = resolve(infer_expr(env, l->value.get()));
      }
      return;
    }
    if (auto* a = dynamic_cast<Assign*>(s)) {
      if (!env.count(a->name))
        type_error(sl, "assignment to undefined '" + a->name + "'");
      unify(env[a->name], infer_expr(env, a->value.get()));
      return;
    }
    if (auto* a = dynamic_cast<AugAssign*>(s)) {
      if (!env.count(a->name))
        type_error(sl, "aug-assign to undefined '" + a->name + "'");
      auto t = env[a->name];
      unify(t, infer_expr(env, a->value.get()));
      auto r = resolve(t);
      if (r->kind != TypeKind::Int && r->kind != TypeKind::Float)
        type_error(sl, "aug-assign requires numeric type");
      return;
    }
    if (auto* a = dynamic_cast<IndexAssign*>(s)) {
      auto bt = infer_expr(env, a->base.get());
      unify(infer_expr(env, a->index.get()), Type::make(TypeKind::Int));
      auto arr = Type::make(TypeKind::Array);
      arr->elem = fresh();
      unify(bt, arr);
      unify(arr->elem, infer_expr(env, a->value.get()));
      return;
    }
    if (auto* a = dynamic_cast<FieldAssign*>(s)) {
      auto* base_name = dynamic_cast<Name*>(a->base.get());
      if (!base_name)
        type_error(a->line, "field assignment requires a variable");
      auto bt = resolve(infer_expr(env, a->base.get()));
      if (bt->kind != TypeKind::Struct)
        type_error(a->line, "field assignment on non-struct");
      size_t idx = bt->field_names.size();
      for (size_t i = 0; i < bt->field_names.size(); ++i) {
        if (bt->field_names[i] == a->field) {
          idx = i;
          break;
        }
      }
      if (idx == bt->field_names.size())
        type_error(a->line, "unknown field '" + a->field + "'");
      unify(bt->fields[idx], infer_expr(env, a->value.get()));
      env[base_name->id] = resolve(bt);
      return;
    }
    if (auto* r = dynamic_cast<Return*>(s)) {
      if (!r->value)
        unify(ret, Type::make(TypeKind::Void));
      else
        unify(ret, infer_expr(env, r->value.get()));
      return;
    }
    if (auto* i = dynamic_cast<If*>(s)) {
      unify(infer_expr(env, i->cond.get()), Type::make(TypeKind::Bool));
      for (auto& st : i->then_body) check_stmt(env, st.get(), ret, in_loop);
      for (auto& [c, body] : i->elifs) {
        unify(infer_expr(env, c.get()), Type::make(TypeKind::Bool));
        for (auto& st : body) check_stmt(env, st.get(), ret, in_loop);
      }
      if (i->has_else)
        for (auto& st : i->else_body) check_stmt(env, st.get(), ret, in_loop);
      return;
    }
    if (auto* w = dynamic_cast<While*>(s)) {
      unify(infer_expr(env, w->cond.get()), Type::make(TypeKind::Bool));
      for (auto& st : w->body) check_stmt(env, st.get(), ret, true);
      return;
    }
    if (auto* f = dynamic_cast<For*>(s)) {
      if (dynamic_cast<Range*>(f->iterable.get())) {
        infer_expr(env, f->iterable.get());
        env[f->var] = Type::make(TypeKind::Int);
      } else {
        auto it = infer_expr(env, f->iterable.get());
        auto arr = Type::make(TypeKind::Array);
        arr->elem = fresh();
        unify(it, arr);
        env[f->var] = resolve(arr->elem);
      }
      for (auto& st : f->body) check_stmt(env, st.get(), ret, true);
      return;
    }
    type_error(sl, "unknown statement");
  }

 private:
  int next_ = 0;
  std::unordered_map<int, TypePtr> subst_;

  void bind(int id, TypePtr t) {
    t = resolve(t);
    if (t->kind == TypeKind::Var && t->var_id == id) return;
    if (occurs(id, t)) type_error(0, "occurs check failed");
    subst_[id] = t;
  }
};

}  // namespace

std::string type_str(const TypePtr& t) {
  if (!t) return "?";
  switch (t->kind) {
    case TypeKind::Int:
      return "int";
    case TypeKind::Usize:
      return "usize";
    case TypeKind::Float:
      return "float";
    case TypeKind::Bool:
      return "bool";
    case TypeKind::Void:
      return "void";
    case TypeKind::String:
      return "str";
    case TypeKind::Ptr:
      return "ptr";
    case TypeKind::Array:
      return "[" + type_str(t->elem) + "]";
    case TypeKind::Struct:
      return t->struct_name;
    case TypeKind::Var:
      return "?" + std::to_string(t->var_id);
    case TypeKind::Func: {
      std::string s = "(";
      for (size_t i = 0; i < t->params.size(); ++i) {
        if (i) s += ", ";
        s += type_str(t->params[i]);
      }
      s += ") -> " + type_str(t->ret);
      return s;
    }
  }
  return "?";
}

TypedProgram typecheck(Program& program) {
  Infer infer;
  TypedProgram out;
  std::unordered_map<std::string, TypePtr> globals;

  for (auto& sd : program.structs) {
    if (infer.struct_types.count(sd.name))
      type_error(sd.line, "duplicate struct '" + sd.name + "'");
    auto st = Type::make(TypeKind::Struct);
    st->struct_name = sd.name;
    for (auto& fd : sd.fields) {
      st->field_names.push_back(fd.name);
      if (fd.ann)
        st->fields.push_back(infer.resolve_ann(fd.ann.get()));
      else
        st->fields.push_back(infer.fresh());
    }
    infer.struct_types[sd.name] = st;
  }

  std::unordered_map<std::string, TypePtr> extern_sym_sigs;
  for (auto& fn : program.funcs) {
    if (infer.struct_types.count(fn.name))
      type_error(fn.line, "name '" + fn.name + "' conflicts with a struct");
    if (fn.is_extern) {
      if (fn.name == "main")
        type_error(fn.line, "extern def cannot be named 'main'");
      std::string sym = fn.abi_name.empty() ? fn.name : fn.abi_name;
      if (compiler_reserved_syms().count(sym))
        type_error(fn.line, "extern def symbol '" + sym +
                                    "' conflicts with a compiler/runtime name");
      if (!fn.ret_ann)
        type_error(fn.line, "extern def '" + fn.name +
                                    "' requires a return type annotation");
      auto ft = Type::make(TypeKind::Func);
      ft->ret = infer.resolve_ann(fn.ret_ann.get());
      auto ret_t = infer.resolve(ft->ret);
      if (ret_t->kind == TypeKind::Usize)
        type_error(fn.line, "extern def '" + fn.name +
                                    "' cannot return usize (use int or ptr)");
      if (!ffi_extern_ret_type(ret_t))
        type_error(fn.line, "extern def '" + fn.name +
                                 "' return type must be int, float, bool, str, ptr, or void");
      for (auto& pd : fn.params) {
        if (!pd.ann)
          type_error(fn.line, "extern def '" + fn.name +
                                      "' requires types on all parameters");
        auto pt = infer.resolve_ann(pd.ann.get());
        auto pr = infer.resolve(pt);
        if (!ffi_scalar_type(pr) && pr->kind != TypeKind::Usize)
          type_error(fn.line, "extern def '" + fn.name +
                                  "' parameters must be int, usize, float, bool, str, or ptr");
        ft->params.push_back(pt);
      }
      if (sym == "malloc") {
        if (ft->params.size() != 1 ||
            infer.resolve(ft->params[0])->kind != TypeKind::Usize ||
            ret_t->kind != TypeKind::Ptr)
          type_error(fn.line,
                     "extern def symbol 'malloc' must have signature (usize) -> ptr");
      } else if (sym == "memcpy") {
        if (ft->params.size() != 3 ||
            infer.resolve(ft->params[0])->kind != TypeKind::Ptr ||
            infer.resolve(ft->params[1])->kind != TypeKind::Ptr ||
            infer.resolve(ft->params[2])->kind != TypeKind::Usize ||
            ret_t->kind != TypeKind::Ptr)
          type_error(fn.line,
                     "extern def symbol 'memcpy' must have signature (ptr, ptr, usize) -> ptr");
      }
      auto prev = extern_sym_sigs.find(sym);
      if (prev != extern_sym_sigs.end()) {
        const auto& pft = prev->second;
        bool same = pft->params.size() == ft->params.size() &&
                    infer.resolve(pft->ret)->kind == ret_t->kind;
        for (size_t i = 0; same && i < ft->params.size(); ++i) {
          if (infer.resolve(pft->params[i])->kind !=
              infer.resolve(ft->params[i])->kind)
            same = false;
        }
        if (!same)
          type_error(fn.line, "conflicting extern signatures for symbol '" +
                                  sym + "'");
      } else {
        extern_sym_sigs[sym] = ft;
      }
      globals[fn.name] = ft;
      continue;
    }
    auto ft = Type::make(TypeKind::Func);
    for (auto& pd : fn.params) {
      if (pd.ann)
        ft->params.push_back(infer.resolve_ann(pd.ann.get()));
      else
        ft->params.push_back(infer.fresh());
    }
    if (fn.ret_ann)
      ft->ret = infer.resolve_ann(fn.ret_ann.get());
    else
      ft->ret = infer.fresh();
    globals[fn.name] = ft;
  }

  for (auto& fn : program.funcs) {
    auto ft = globals[fn.name];
    if (fn.is_extern) {
      TypedFunc tf;
      tf.def = &fn;
      tf.type = ft;
      out.funcs.push_back(tf);
      continue;
    }
    auto env = globals;
    for (size_t i = 0; i < fn.params.size(); ++i)
      env[fn.params[i].name] = ft->params[i];
    for (auto& st : fn.body) infer.check_stmt(env, st.get(), ft->ret, false);
    for (auto& p : ft->params) {
      if (infer.resolve(p)->kind == TypeKind::Var)
        infer.unify(p, Type::make(TypeKind::Int));
    }
    if (infer.resolve(ft->ret)->kind == TypeKind::Var)
      infer.unify(ft->ret, Type::make(TypeKind::Void));
    ft = infer.resolve(ft);
    globals[fn.name] = ft;
    TypedFunc tf;
    tf.def = &fn;
    tf.type = ft;
    out.funcs.push_back(tf);
  }

  for (auto& sd : program.structs) {
    auto st = infer.resolve(infer.struct_types[sd.name]);
    for (auto& f : st->fields) {
      if (f->kind == TypeKind::Var) {
        infer.unify(f, Type::make(TypeKind::Int));
        f = infer.resolve(f);
      }
    }
    st = infer.resolve(st);
    infer.struct_types[sd.name] = st;
    TypedStruct ts;
    ts.def = &sd;
    ts.type = st;
    out.structs.push_back(ts);
    out.struct_types[sd.name] = st;
  }

  if (!globals.count("main"))
    type_error(0, "program must define def main()");
  auto main_t = infer.resolve(globals["main"]);
  if (main_t->kind != TypeKind::Func || main_t->ret->kind != TypeKind::Int)
    type_error(0, "main must return int");
  if (!main_t->params.empty())
    type_error(0, "main must take no parameters");

  out.globals = globals;
  return out;
}