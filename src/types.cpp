#include "types.hpp"
#include "diag.hpp"
#include "ffi_builtins.hpp"
#include <stdexcept>
#include <unordered_set>

namespace {

[[noreturn]] void type_error(int line, const std::string& msg) {
  diag::fail(line > 0 ? line : 0, 0, msg);
}

bool ffi_scalar_type(const TypePtr& t) {
  return t->kind == TypeKind::Int || t->kind == TypeKind::I64 ||
         t->kind == TypeKind::U8 || t->kind == TypeKind::Float ||
         t->kind == TypeKind::Bool || t->kind == TypeKind::String ||
         t->kind == TypeKind::Ptr;
}

bool ffi_extern_ret_type(const TypePtr& t) {
  return ffi_scalar_type(t) || t->kind == TypeKind::Usize ||
         t->kind == TypeKind::Void;
}

const std::unordered_set<std::string>& compiler_reserved_syms() {
  static const std::unordered_set<std::string> k = []() {
    std::unordered_set<std::string> s = {
        "printf",     "strlen",      "strcmp",       "exit",
        "snprintf",   "atoi",        "mylang_dlopen", "mylang_dlsym",
        "mylang_dlclose", "mylang_ffie_null_abort", "print", "len",
        "assert",     "str",         "int",          "i64",
        "float",      "dlopen",
        "dlsym",      "dlclose",     "dlerror",      "is_null",      "null",
        "ptr_to_int", "int_to_ptr",  "ptr_to_usize", "usize_to_ptr",
        "ptr_to_str", "str_to_ptr",  "ptr_add",      "ptr_diff",     "load_u8",
        "store_u8",   "load_u16",    "store_u16",    "load_i16",     "store_i16",
        "load_i32",   "store_i32",   "load_i64",     "store_i64",    "load_f32",
        "store_f32",  "load_f64",    "store_f64",    "load_usize",   "store_usize",
        "load_ptr",   "store_ptr",   "array_ptr",    "sizeof",       "alignof",
        "offsetof",   "addr_of",
        "fn_ptr",     "u8",          "bytes_from_ptr", "cap",
        "push",       "pop",         "splice",         "splice_mut",
        "str_bytes",  "bytes_to_str", "mylang_norm_index", "mylang_arr_slice",
        "mylang_arr_splice", "mylang_arr_concat", "mylang_arr_push_slot",
        "mylang_arr_pop_slot", "mylang_arr_splice_mut", "mylang_str_slice",
        "mylang_str_splice", "mylang_str_byte_at", "mylang_str_bytes",
        "mylang_bytes_to_str", "has", "get", "del", "keys", "values",
        "mylang_map_new", "mylang_map_set_slot", "mylang_map_get_slot",
        "mylang_map_get_slot_checked", "mylang_map_has", "mylang_map_del",
        "mylang_map_len", "mylang_map_keys", "mylang_map_values", "main"};
    for (const auto& rc : raw_call_specs()) s.insert(rc.name);
    return s;
  }();
  return k;
}

std::string callee_name(Expr* func) {
  if (auto* fname = dynamic_cast<Name*>(func)) return fname->id;
  if (auto* fg = dynamic_cast<FieldGet*>(func)) {
    std::string b = callee_name(fg->base.get());
    if (!b.empty()) return b + "." + fg->field;
  }
  return {};
}

bool extract_dotted_path(Expr* e, std::vector<std::string>& out) {
  if (auto* nm = dynamic_cast<Name*>(e)) {
    out.push_back(nm->id);
    return true;
  }
  if (auto* fg = dynamic_cast<FieldGet*>(e)) {
    if (!extract_dotted_path(fg->base.get(), out)) return false;
    out.push_back(fg->field);
    return true;
  }
  return false;
}

bool is_unit_enum_type(const TypePtr& et) {
  for (const auto& vf : et->variant_fields) {
    if (!vf.empty()) return false;
  }
  return true;
}

bool is_hashable_key_type(const TypePtr& t) {
  if (!t) return false;
  if (t->kind == TypeKind::Int || t->kind == TypeKind::I64 ||
      t->kind == TypeKind::U8 || t->kind == TypeKind::Usize ||
      t->kind == TypeKind::Bool || t->kind == TypeKind::String ||
      t->kind == TypeKind::Ptr)
    return true;
  if (t->kind == TypeKind::Enum) return is_unit_enum_type(t);
  return false;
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
    if (t->kind == TypeKind::Map) {
      auto out = Type::make(TypeKind::Map);
      out->key = resolve(t->key);
      out->val = resolve(t->val);
      return out;
    }
    if (t->kind == TypeKind::Struct) {
      auto out = Type::make(TypeKind::Struct);
      out->struct_name = t->struct_name;
      out->field_names = t->field_names;
      out->field_defaults = t->field_defaults;
      out->def_mod_prefix = t->def_mod_prefix;
      for (auto& f : t->fields) out->fields.push_back(resolve(f));
      return out;
    }
    if (t->kind == TypeKind::Enum) {
      auto eit = enum_types.find(t->enum_name);
      const TypePtr& src = (eit != enum_types.end()) ? eit->second : t;
      auto out = Type::make(TypeKind::Enum);
      out->enum_name = src->enum_name;
      out->variant_names = src->variant_names;
      for (auto& vf : src->variant_fields) {
        std::vector<TypePtr> rf;
        for (auto& f : vf) rf.push_back(resolve(f));
        out->variant_fields.push_back(std::move(rf));
      }
      return out;
    }
    if (t->kind == TypeKind::Func) {
      auto out = Type::make(TypeKind::Func);
      for (auto& p : t->params) out->params.push_back(resolve(p));
      out->param_names = t->param_names;
      out->param_defaults = t->param_defaults;
      out->param_mut = t->param_mut;
      out->def_mod_prefix = t->def_mod_prefix;
      out->ret = resolve(t->ret);
      out->is_variadic = t->is_variadic;
      out->is_dyn = t->is_dyn;
      return out;
    }
    return t;
  }

  bool occurs(int id, TypePtr t) {
    t = resolve(t);
    if (t->kind == TypeKind::Var) return t->var_id == id;
    if (t->kind == TypeKind::Array) return occurs(id, t->elem);
    if (t->kind == TypeKind::Map)
      return occurs(id, t->key) || occurs(id, t->val);
    if (t->kind == TypeKind::Struct) {
      for (auto& f : t->fields)
        if (occurs(id, f)) return true;
      return false;
    }
    if (t->kind == TypeKind::Enum) {
      for (auto& vf : t->variant_fields)
        for (auto& f : vf)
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

  void unify(TypePtr a, TypePtr b, int line = 0) {
    a = resolve(a);
    b = resolve(b);
    if (a->kind == TypeKind::Var) {
      bind(a->var_id, b, line);
      return;
    }
    if (b->kind == TypeKind::Var) {
      bind(b->var_id, a, line);
      return;
    }
    if (a->kind != b->kind)
      type_error(line, "type mismatch: " + type_str(a) + " vs " +
                           type_str(b));
    if (a->kind == TypeKind::Array) unify(a->elem, b->elem, line);
    if (a->kind == TypeKind::Map) {
      unify(a->key, b->key, line);
      unify(a->val, b->val, line);
    }
    if (a->kind == TypeKind::Struct) {
      if (a->struct_name != b->struct_name)
        type_error(line, "struct type mismatch: " + a->struct_name +
                             " vs " + b->struct_name);
      if (a->fields.size() != b->fields.size())
        type_error(line, "struct field count mismatch");
      for (size_t i = 0; i < a->fields.size(); ++i)
        unify(a->fields[i], b->fields[i], line);
    }
    if (a->kind == TypeKind::Enum) {
      if (a->enum_name != b->enum_name)
        type_error(line, "enum type mismatch: " + a->enum_name + " vs " +
                             b->enum_name);
    }
    if (a->kind == TypeKind::Func) {
      if (a->params.size() != b->params.size())
        type_error(line, "function arity mismatch");
      for (size_t i = 0; i < a->params.size(); ++i)
        unify(a->params[i], b->params[i], line);
      unify(a->ret, b->ret, line);
    }
  }

  void check_i64_arg(TypePtr actual, int line) {
    auto r = resolve(actual);
    if (r->kind == TypeKind::Var) {
      unify(actual, Type::make(TypeKind::I64), line);
      return;
    }
    if (r->kind == TypeKind::I64 || r->kind == TypeKind::Int) return;
    type_error(line, "type mismatch: " + type_str(r) + " vs i64");
  }

  void check_usize_arg(TypePtr actual, int line) {
    auto r = resolve(actual);
    if (r->kind == TypeKind::Var) {
      unify(actual, Type::make(TypeKind::Usize), line);
      return;
    }
    if (r->kind == TypeKind::Usize || r->kind == TypeKind::Int) return;
    type_error(line, "type mismatch: " + type_str(r) + " vs usize");
  }

  void check_u8_arg(TypePtr actual, int line) {
    auto r = resolve(actual);
    if (r->kind == TypeKind::Var) {
      unify(actual, Type::make(TypeKind::U8), line);
      return;
    }
    if (r->kind == TypeKind::U8 || r->kind == TypeKind::Int) return;
    type_error(line, "type mismatch: " + type_str(r) + " vs u8");
  }

  std::unordered_map<std::string, TypePtr> struct_types;
  std::unordered_map<std::string, TypePtr> enum_types;
  std::unordered_map<std::string, TypePtr> const_types;
  std::unordered_set<std::string> local_names;
  std::unordered_map<const Lambda*, LambdaInfo> lambdas;
  std::string cur_mod_prefix;
  TypePtr cur_ret_type;

  static void collect_free_expr(const Expr* e,
                                const std::unordered_set<std::string>& bound,
                                std::vector<std::string>& out,
                                std::unordered_set<std::string>& seen) {
    if (!e) return;
    if (auto* nm = dynamic_cast<const Name*>(e)) {
      if (!bound.count(nm->id) && seen.insert(nm->id).second)
        out.push_back(nm->id);
      return;
    }
    if (auto* u = dynamic_cast<const UnaryOp*>(e)) {
      collect_free_expr(u->operand.get(), bound, out, seen);
    } else if (auto* b = dynamic_cast<const BinOp*>(e)) {
      collect_free_expr(b->left.get(), bound, out, seen);
      collect_free_expr(b->right.get(), bound, out, seen);
    } else if (auto* c = dynamic_cast<const Call*>(e)) {
      collect_free_expr(c->func.get(), bound, out, seen);
      for (const auto& a : c->args) collect_free_expr(a.get(), bound, out, seen);
    } else if (auto* ix = dynamic_cast<const Index*>(e)) {
      collect_free_expr(ix->base.get(), bound, out, seen);
      collect_free_expr(ix->index.get(), bound, out, seen);
    } else if (auto* sl = dynamic_cast<const Slice*>(e)) {
      collect_free_expr(sl->base.get(), bound, out, seen);
      collect_free_expr(sl->start.get(), bound, out, seen);
      collect_free_expr(sl->end_excl.get(), bound, out, seen);
    } else if (auto* fg = dynamic_cast<const FieldGet*>(e)) {
      collect_free_expr(fg->base.get(), bound, out, seen);
    } else if (auto* tr = dynamic_cast<const TryExpr*>(e)) {
      collect_free_expr(tr->operand.get(), bound, out, seen);
    } else if (auto* al = dynamic_cast<const ArrayLit*>(e)) {
      for (const auto& el : al->elems)
        collect_free_expr(el.get(), bound, out, seen);
    } else if (auto* dl = dynamic_cast<const DictLit*>(e)) {
      for (const auto& [k, v] : dl->entries) {
        collect_free_expr(k.get(), bound, out, seen);
        collect_free_expr(v.get(), bound, out, seen);
      }
    } else if (auto* rg = dynamic_cast<const Range*>(e)) {
      collect_free_expr(rg->start.get(), bound, out, seen);
      collect_free_expr(rg->end_excl.get(), bound, out, seen);
    } else if (auto* lam = dynamic_cast<const Lambda*>(e)) {
      auto inner_bound = bound;
      for (const auto& p : lam->params) inner_bound.insert(p.name);
      collect_free_stmts(lam->body, inner_bound, out, seen);
    }
  }

  static void collect_free_stmts(const std::vector<StmtPtr>& stmts,
                                 std::unordered_set<std::string>& bound,
                                 std::vector<std::string>& out,
                                 std::unordered_set<std::string>& seen) {
    for (const auto& sp : stmts) {
      const Stmt* s = sp.get();
      if (auto* es = dynamic_cast<const ExprStmt*>(s)) {
        collect_free_expr(es->expr.get(), bound, out, seen);
      } else if (auto* l = dynamic_cast<const Let*>(s)) {
        collect_free_expr(l->value.get(), bound, out, seen);
        bound.insert(l->name);
      } else if (auto* a = dynamic_cast<const Assign*>(s)) {
        if (!bound.count(a->name) && seen.insert(a->name).second)
          out.push_back(a->name);
        collect_free_expr(a->value.get(), bound, out, seen);
      } else if (auto* a = dynamic_cast<const AugAssign*>(s)) {
        if (!bound.count(a->name) && seen.insert(a->name).second)
          out.push_back(a->name);
        collect_free_expr(a->value.get(), bound, out, seen);
      } else if (auto* a = dynamic_cast<const IndexAssign*>(s)) {
        collect_free_expr(a->base.get(), bound, out, seen);
        collect_free_expr(a->index.get(), bound, out, seen);
        collect_free_expr(a->value.get(), bound, out, seen);
      } else if (auto* a = dynamic_cast<const FieldAssign*>(s)) {
        collect_free_expr(a->base.get(), bound, out, seen);
        collect_free_expr(a->value.get(), bound, out, seen);
      } else if (auto* r = dynamic_cast<const Return*>(s)) {
        collect_free_expr(r->value.get(), bound, out, seen);
      } else if (auto* d = dynamic_cast<const Defer*>(s)) {
        std::vector<StmtPtr> dummy;
        // walk single stmt without moving
        const Stmt* ds = d->stmt.get();
        if (auto* es2 = dynamic_cast<const ExprStmt*>(ds))
          collect_free_expr(es2->expr.get(), bound, out, seen);
        else if (auto* a2 = dynamic_cast<const Assign*>(ds)) {
          if (!bound.count(a2->name) && seen.insert(a2->name).second)
            out.push_back(a2->name);
          collect_free_expr(a2->value.get(), bound, out, seen);
        }
      } else if (auto* i = dynamic_cast<const If*>(s)) {
        collect_free_expr(i->cond.get(), bound, out, seen);
        auto b1 = bound;
        collect_free_stmts(i->then_body, b1, out, seen);
        for (const auto& [ec, eb] : i->elifs) {
          collect_free_expr(ec.get(), bound, out, seen);
          auto bi = bound;
          collect_free_stmts(eb, bi, out, seen);
        }
        auto b2 = bound;
        collect_free_stmts(i->else_body, b2, out, seen);
      } else if (auto* w = dynamic_cast<const While*>(s)) {
        collect_free_expr(w->cond.get(), bound, out, seen);
        auto bw = bound;
        collect_free_stmts(w->body, bw, out, seen);
      } else if (auto* f = dynamic_cast<const For*>(s)) {
        collect_free_expr(f->iterable.get(), bound, out, seen);
        auto bf = bound;
        bf.insert(f->var);
        collect_free_stmts(f->body, bf, out, seen);
      } else if (auto* m = dynamic_cast<const Match*>(s)) {
        collect_free_expr(m->scrutinee.get(), bound, out, seen);
        for (const auto& arm : m->arms) {
          auto bm = bound;
          for (const auto& bn : arm.pat.bindings) {
            if (bn != "_") bm.insert(bn);
          }
          collect_free_stmts(arm.body, bm, out, seen);
        }
      }
    }
  }

  TypePtr find_enum(const std::string& name) {
    auto it = enum_types.find(name);
    if (it != enum_types.end()) return resolve(it->second);
    if (!cur_mod_prefix.empty()) {
      auto mit = enum_types.find(cur_mod_prefix + name);
      if (mit != enum_types.end()) return resolve(mit->second);
    }
    return nullptr;
  }

  std::pair<TypePtr, size_t> resolve_enum_variant(Expr* e, int line) {
    std::vector<std::string> parts;
    if (!extract_dotted_path(e, parts)) return {nullptr, 0};
    TypePtr et;
    std::string vname;
    if (parts.size() == 2) {
      et = find_enum(parts[0]);
      vname = parts[1];
    } else if (parts.size() == 3) {
      et = find_enum(parts[0] + "." + parts[1]);
      vname = parts[2];
    }
    if (!et) return {nullptr, 0};
    for (size_t i = 0; i < et->variant_names.size(); ++i) {
      if (et->variant_names[i] == vname) return {et, i};
    }
    type_error(line, "unknown variant '" + vname + "' on enum '" +
                         et->enum_name + "'");
  }

  TypePtr resolve_ann(const TypeAnn* a, int line = 0) {
    if (!a) return fresh();
    if (a->is_func) {
      auto ft = Type::make(TypeKind::Func);
      for (const auto& fp : a->fn_params)
        ft->params.push_back(resolve_ann(fp.get(), line));
      ft->ret = a->fn_ret ? resolve_ann(a->fn_ret.get(), line)
                          : Type::make(TypeKind::Void);
      return ft;
    }
    if (a->elem) {
      auto arr = Type::make(TypeKind::Array);
      arr->elem = resolve_ann(a->elem.get(), line);
      return arr;
    }
    if (a->key && a->val) {
      auto mp = Type::make(TypeKind::Map);
      mp->key = resolve_ann(a->key.get(), line);
      mp->val = resolve_ann(a->val.get(), line);
      auto kr = resolve(mp->key);
      if (kr->kind != TypeKind::Var && !is_hashable_key_type(kr))
        type_error(line, "dict key type '" + type_str(kr) +
                             "' is not hashable (expected str, int, u8, usize, "
                             "bool, ptr, or unit enum)");
      return mp;
    }
    if (a->name == "int") return Type::make(TypeKind::Int);
    if (a->name == "i64") return Type::make(TypeKind::I64);
    if (a->name == "u8") return Type::make(TypeKind::U8);
    if (a->name == "usize") return Type::make(TypeKind::Usize);
    if (a->name == "float") return Type::make(TypeKind::Float);
    if (a->name == "bool") return Type::make(TypeKind::Bool);
    if (a->name == "str") return Type::make(TypeKind::String);
    if (a->name == "ptr") return Type::make(TypeKind::Ptr);
    if (a->name == "void") return Type::make(TypeKind::Void);
    auto it = struct_types.find(a->name);
    if (it != struct_types.end()) return resolve(it->second);
    if (!cur_mod_prefix.empty()) {
      auto mit = struct_types.find(cur_mod_prefix + a->name);
      if (mit != struct_types.end()) return resolve(mit->second);
    }
    if (auto et = find_enum(a->name)) return et;
    type_error(line, "unknown type '" + a->name + "'");
  }

  TypePtr infer_lambda(std::unordered_map<std::string, TypePtr>& env,
                       Lambda* lam, TypePtr expected_fn = nullptr) {
    auto ft = Type::make(TypeKind::Func);
    TypePtr exp = expected_fn ? resolve(expected_fn) : nullptr;
    for (size_t i = 0; i < lam->params.size(); ++i) {
      TypePtr pt = lam->params[i].ann
                       ? resolve_ann(lam->params[i].ann.get(), lam->line)
                       : fresh();
      if (exp && exp->kind == TypeKind::Func &&
          exp->params.size() == lam->params.size()) {
        unify(pt, exp->params[i], lam->line);
      }
      ft->params.push_back(pt);
      ft->param_names.push_back(lam->params[i].name);
    }
    ft->ret = lam->ret_ann ? resolve_ann(lam->ret_ann.get(), lam->line) : fresh();
    if (exp && exp->kind == TypeKind::Func) {
      unify(ft->ret, exp->ret, lam->line);
    }

    // Determine captured outer local variables in deterministic order.
    std::unordered_set<std::string> bound;
    for (const auto& p : lam->params) bound.insert(p.name);
    std::vector<std::string> free_vars;
    std::unordered_set<std::string> seen;
    collect_free_stmts(lam->body, bound, free_vars, seen);
    LambdaInfo info;
    info.type = ft;
    for (const auto& fv : free_vars) {
      if (local_names.count(fv) && env.count(fv)) {
        info.captures.emplace_back(fv, env[fv]);
      }
    }

    auto inner_env = env;
    auto saved_locals = local_names;
    auto saved_ret = cur_ret_type;
    for (size_t i = 0; i < lam->params.size(); ++i) {
      inner_env[lam->params[i].name] = ft->params[i];
      local_names.insert(lam->params[i].name);
    }
    cur_ret_type = ft->ret;
    for (auto& st : lam->body) check_stmt(inner_env, st.get(), ft->ret, false);
    cur_ret_type = saved_ret;
    local_names = std::move(saved_locals);

    if (resolve(ft->ret)->kind == TypeKind::Var)
      unify(ft->ret, Type::make(TypeKind::Void), lam->line);

    lambdas[lam] = std::move(info);
    return resolve(ft);
  }

  ExprPtr clone_default_expr(const Expr* e, int call_line,
                             const std::string& def_mod,
                             const std::unordered_map<std::string, TypePtr>& env) const {
    if (!e) return nullptr;
    if (auto* x = dynamic_cast<const IntLit*>(e)) {
      auto r = std::make_unique<IntLit>();
      r->line = call_line;
      r->value = x->value;
      return r;
    }
    if (auto* x = dynamic_cast<const FloatLit*>(e)) {
      auto r = std::make_unique<FloatLit>();
      r->line = call_line;
      r->value = x->value;
      return r;
    }
    if (auto* x = dynamic_cast<const BoolLit*>(e)) {
      auto r = std::make_unique<BoolLit>();
      r->line = call_line;
      r->value = x->value;
      return r;
    }
    if (auto* x = dynamic_cast<const StringLit*>(e)) {
      auto r = std::make_unique<StringLit>();
      r->line = call_line;
      r->value = x->value;
      return r;
    }
    if (auto* x = dynamic_cast<const Name*>(e)) {
      if (!def_mod.empty()) {
        std::string qual = def_mod + x->id;
        if (const_types.count(qual) || env.count(qual) ||
            struct_types.count(qual) || enum_types.count(qual)) {
          auto base = std::make_unique<Name>();
          base->line = call_line;
          base->id = def_mod.substr(0, def_mod.size() - 1);
          auto fg = std::make_unique<FieldGet>();
          fg->line = call_line;
          fg->base = std::move(base);
          fg->field = x->id;
          return fg;
        }
      }
      auto r = std::make_unique<Name>();
      r->line = call_line;
      r->id = x->id;
      return r;
    }
    if (auto* x = dynamic_cast<const UnaryOp*>(e)) {
      auto r = std::make_unique<UnaryOp>();
      r->line = call_line;
      r->op = x->op;
      r->operand = clone_default_expr(x->operand.get(), call_line, def_mod, env);
      return r;
    }
    if (auto* x = dynamic_cast<const BinOp*>(e)) {
      auto r = std::make_unique<BinOp>();
      r->line = call_line;
      r->op = x->op;
      r->left = clone_default_expr(x->left.get(), call_line, def_mod, env);
      r->right = clone_default_expr(x->right.get(), call_line, def_mod, env);
      return r;
    }
    if (auto* x = dynamic_cast<const Call*>(e)) {
      auto r = std::make_unique<Call>();
      r->line = call_line;
      r->func = clone_default_expr(x->func.get(), call_line, def_mod, env);
      for (const auto& a : x->args)
        r->args.push_back(clone_default_expr(a.get(), call_line, def_mod, env));
      r->arg_names = x->arg_names;
      return r;
    }
    if (auto* x = dynamic_cast<const Index*>(e)) {
      auto r = std::make_unique<Index>();
      r->line = call_line;
      r->base = clone_default_expr(x->base.get(), call_line, def_mod, env);
      r->index = clone_default_expr(x->index.get(), call_line, def_mod, env);
      return r;
    }
    if (auto* x = dynamic_cast<const Slice*>(e)) {
      auto r = std::make_unique<Slice>();
      r->line = call_line;
      r->base = clone_default_expr(x->base.get(), call_line, def_mod, env);
      r->start = clone_default_expr(x->start.get(), call_line, def_mod, env);
      r->end_excl = clone_default_expr(x->end_excl.get(), call_line, def_mod, env);
      return r;
    }
    if (auto* x = dynamic_cast<const FieldGet*>(e)) {
      auto r = std::make_unique<FieldGet>();
      r->line = call_line;
      r->base = clone_default_expr(x->base.get(), call_line, def_mod, env);
      r->field = x->field;
      return r;
    }
    if (auto* x = dynamic_cast<const ArrayLit*>(e)) {
      auto r = std::make_unique<ArrayLit>();
      r->line = call_line;
      for (const auto& el : x->elems)
        r->elems.push_back(clone_default_expr(el.get(), call_line, def_mod, env));
      return r;
    }
    if (auto* x = dynamic_cast<const DictLit*>(e)) {
      auto r = std::make_unique<DictLit>();
      r->line = call_line;
      for (const auto& [k, v] : x->entries)
        r->entries.push_back({clone_default_expr(k.get(), call_line, def_mod, env),
                              clone_default_expr(v.get(), call_line, def_mod, env)});
      return r;
    }
    type_error(call_line, "unsupported expression in default value");
  }

  TypePtr infer_expr(std::unordered_map<std::string, TypePtr>& env, Expr* e) {
    if (auto* lam = dynamic_cast<Lambda*>(e)) {
      return infer_lambda(env, lam);
    }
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
      if (it == env.end() && !cur_mod_prefix.empty()) {
        auto cit = const_types.find(cur_mod_prefix + n->id);
        if (cit != const_types.end()) return resolve(cit->second);
      }
      if (it == env.end())
        type_error(n->line, "undefined variable '" + n->id + "'");
      return it->second;
    }
    if (auto* u = dynamic_cast<UnaryOp*>(e)) {
      if (u->op == "not") {
        unify(infer_expr(env, u->operand.get()), Type::make(TypeKind::Bool),
              u->line);
        return Type::make(TypeKind::Bool);
      }
      if (u->op == "~") {
        auto t = infer_expr(env, u->operand.get());
        auto r = resolve(t);
        if (r->kind == TypeKind::Var) {
          unify(t, Type::make(TypeKind::Int), u->line);
          r = resolve(t);
        }
        if (r->kind != TypeKind::Int && r->kind != TypeKind::I64 &&
            r->kind != TypeKind::U8 && r->kind != TypeKind::Usize)
          type_error(u->line, "'~' requires int, i64, u8, or usize");
        return r;
      }
      if (u->op == "-") {
        auto t = infer_expr(env, u->operand.get());
        auto r = resolve(t);
        if (r->kind == TypeKind::Float || r->kind == TypeKind::Var) {
          if (r->kind == TypeKind::Var)
            unify(t, Type::make(TypeKind::Int), u->line);
          r = resolve(t);
        }
        if (r->kind == TypeKind::Float) return Type::make(TypeKind::Float);
        if (r->kind == TypeKind::I64) return Type::make(TypeKind::I64);
        unify(t, Type::make(TypeKind::Int), u->line);
        return Type::make(TypeKind::Int);
      }
    }
    if (auto* b = dynamic_cast<BinOp*>(e)) {
      if (b->op == "and" || b->op == "or") {
        unify(infer_expr(env, b->left.get()), Type::make(TypeKind::Bool),
              b->line);
        unify(infer_expr(env, b->right.get()), Type::make(TypeKind::Bool),
              b->line);
        return Type::make(TypeKind::Bool);
      }
      auto lt = infer_expr(env, b->left.get());
      auto rt = infer_expr(env, b->right.get());
      auto la0 = resolve(lt);
      auto ra0 = resolve(rt);
      if (b->op == "in" || b->op == "not in") {
        if (ra0->kind == TypeKind::Map) {
          auto kr = resolve(ra0->key);
          if (kr->kind == TypeKind::U8)
            check_u8_arg(lt, b->line);
          else if (kr->kind == TypeKind::Usize)
            check_usize_arg(lt, b->line);
          else if (kr->kind == TypeKind::I64)
            check_i64_arg(lt, b->line);
          else
            unify(ra0->key, lt, b->line);
          kr = resolve(ra0->key);
          if (kr->kind != TypeKind::Var && !is_hashable_key_type(kr))
            type_error(b->line, "dict key type '" + type_str(kr) + "' is not hashable");
          return Type::make(TypeKind::Bool);
        }
        if (ra0->kind == TypeKind::String) {
          unify(lt, Type::make(TypeKind::String), b->line);
          return Type::make(TypeKind::Bool);
        }
        type_error(b->line, "'" + b->op + "' requires a dict or str on the right-hand side");
      }
      // string or array concat
      if (b->op == "+") {
        if (la0->kind == TypeKind::String || ra0->kind == TypeKind::String) {
          unify(lt, Type::make(TypeKind::String), b->line);
          unify(rt, Type::make(TypeKind::String), b->line);
          return Type::make(TypeKind::String);
        }
        if (la0->kind == TypeKind::Array || ra0->kind == TypeKind::Array) {
          auto arr = Type::make(TypeKind::Array);
          arr->elem = fresh();
          unify(lt, arr, b->line);
          unify(rt, arr, b->line);
          return resolve(arr);
        }
      }
      // string equality
      if ((b->op == "==" || b->op == "!=") &&
          (la0->kind == TypeKind::String || ra0->kind == TypeKind::String)) {
        unify(lt, Type::make(TypeKind::String), b->line);
        unify(rt, Type::make(TypeKind::String), b->line);
        return Type::make(TypeKind::Bool);
      }
      // unit enum equality
      if ((b->op == "==" || b->op == "!=") &&
          (la0->kind == TypeKind::Enum || ra0->kind == TypeKind::Enum)) {
        unify(lt, rt, b->line);
        auto et = resolve(lt);
        if (!is_unit_enum_type(et))
          type_error(b->line,
                     "'=='/'!=' is only supported on unit enums; use match "
                     "for enums with payloads");
        return Type::make(TypeKind::Bool);
      }
      TypePtr shared;
      if ((la0->kind == TypeKind::I64 && ra0->kind == TypeKind::Int) ||
          (la0->kind == TypeKind::Int && ra0->kind == TypeKind::I64)) {
        shared = Type::make(TypeKind::I64);
      } else if ((la0->kind == TypeKind::Usize && ra0->kind == TypeKind::Int) ||
                 (la0->kind == TypeKind::Int && ra0->kind == TypeKind::Usize)) {
        shared = Type::make(TypeKind::Usize);
      } else if ((la0->kind == TypeKind::U8 && ra0->kind == TypeKind::Int) ||
                 (la0->kind == TypeKind::Int && ra0->kind == TypeKind::U8)) {
        shared = Type::make(TypeKind::U8);
      } else {
        auto num = fresh();
        unify(lt, num, b->line);
        unify(rt, num, b->line);
        shared = resolve(num);
        if (shared->kind == TypeKind::Var) {
          unify(num, Type::make(TypeKind::Int), b->line);
          shared = resolve(num);
        }
      }
      if (shared->kind != TypeKind::Int && shared->kind != TypeKind::I64 &&
          shared->kind != TypeKind::Float && shared->kind != TypeKind::Usize &&
          shared->kind != TypeKind::U8)
        type_error(b->line, "invalid operands for " + b->op);
      if (b->op == "==" || b->op == "!=" || b->op == "<" || b->op == ">" ||
          b->op == "<=" || b->op == ">=")
        return Type::make(TypeKind::Bool);
      if (b->op == "+" || b->op == "-" || b->op == "*" || b->op == "/" ||
          b->op == "%") {
        if (b->op == "%" && shared->kind != TypeKind::Int &&
            shared->kind != TypeKind::I64 && shared->kind != TypeKind::Usize &&
            shared->kind != TypeKind::U8)
          type_error(b->line, "% requires int, i64, u8, or usize");
        if (shared->kind == TypeKind::Float) return Type::make(TypeKind::Float);
        if (shared->kind == TypeKind::I64) return Type::make(TypeKind::I64);
        if (shared->kind == TypeKind::Usize) return Type::make(TypeKind::Usize);
        if (shared->kind == TypeKind::U8) return Type::make(TypeKind::U8);
        return Type::make(TypeKind::Int);
      }
      if (b->op == "&" || b->op == "|" || b->op == "^" || b->op == "<<" ||
          b->op == ">>") {
        if (shared->kind != TypeKind::Int && shared->kind != TypeKind::I64 &&
            shared->kind != TypeKind::Usize && shared->kind != TypeKind::U8)
          type_error(b->line, b->op + " requires int, i64, u8, or usize");
        return Type::make(shared->kind);
      }
      type_error(b->line, "unknown operator " + b->op);
    }
    if (auto* tr = dynamic_cast<TryExpr*>(e)) {
      auto st = resolve(infer_expr(env, tr->operand.get()));
      if (st->kind != TypeKind::Enum)
        type_error(tr->line, "'?' requires a Result-like enum value (got " +
                                 type_str(st) + ")");
      int ok_idx = -1, err_idx = -1;
      for (size_t i = 0; i < st->variant_names.size(); ++i) {
        if (st->variant_names[i] == "Ok") ok_idx = static_cast<int>(i);
        if (st->variant_names[i] == "Err") err_idx = static_cast<int>(i);
      }
      if (ok_idx < 0 || err_idx < 0 ||
          st->variant_fields[ok_idx].size() > 1 ||
          st->variant_fields[err_idx].size() != 1)
        type_error(tr->line,
                   "'?' requires an enum with Ok (0 or 1 field) and Err (1 field)");
      if (!cur_ret_type)
        type_error(tr->line, "'?' can only be used inside a function");
      auto rt = resolve(cur_ret_type);
      if (rt->kind == TypeKind::Var) {
        unify(cur_ret_type, st, tr->line);
        rt = resolve(cur_ret_type);
      }
      if (rt->kind != TypeKind::Enum)
        type_error(tr->line,
                   "'?' requires enclosing function to return a Result-like enum (got " +
                       type_str(rt) + ")");
      int ret_err_idx = -1;
      for (size_t i = 0; i < rt->variant_names.size(); ++i) {
        if (rt->variant_names[i] == "Err") ret_err_idx = static_cast<int>(i);
      }
      if (ret_err_idx < 0 || rt->variant_fields[ret_err_idx].size() != 1)
        type_error(tr->line,
                   "enclosing function return enum '" + rt->enum_name +
                       "' has no single-field Err variant for '?'");
      unify(st->variant_fields[err_idx][0],
            rt->variant_fields[ret_err_idx][0], tr->line);
      if (st->variant_fields[ok_idx].empty()) return Type::make(TypeKind::Void);
      return resolve(st->variant_fields[ok_idx][0]);
    }
    if (auto* c = dynamic_cast<Call*>(e)) {
      auto reject_named = [&](const std::string& what) {
        if (!c->arg_names.empty())
          type_error(c->line, "named arguments are not supported for " + what);
      };
      auto resolve_named = [&](const std::vector<std::string>& names,
                               const std::vector<const Expr*>& defaults,
                               const std::string& def_mod, size_t skip_prefix,
                               const std::string& what) {
        if (names.size() < skip_prefix) {
          if (!c->arg_names.empty())
            type_error(c->line, "named arguments are not supported for " + what);
          return;
        }
        size_t n = names.size() - skip_prefix;
        if (c->arg_names.empty()) {
          if (c->args.size() < n && defaults.size() >= skip_prefix + n) {
            bool all_defaultable = true;
            for (size_t j = c->args.size(); j < n; ++j) {
              if (!defaults[skip_prefix + j]) {
                all_defaultable = false;
                break;
              }
            }
            if (all_defaultable) {
              for (size_t j = c->args.size(); j < n; ++j) {
                c->args.push_back(clone_default_expr(defaults[skip_prefix + j],
                                                     c->line, def_mod, env));
              }
            }
          }
          return;
        }
        std::vector<ExprPtr> ordered(n);
        std::vector<bool> filled(n, false);
        for (size_t i = 0; i < c->args.size(); ++i) {
          const std::string& an = c->arg_names[i];
          if (an.empty()) {
            if (i >= n)
              type_error(c->line, "too many arguments calling " + what);
            ordered[i] = std::move(c->args[i]);
            filled[i] = true;
          } else {
            int found = -1;
            for (size_t j = 0; j < n; ++j) {
              if (!names[skip_prefix + j].empty() &&
                  names[skip_prefix + j] == an) {
                found = static_cast<int>(j);
                break;
              }
            }
            if (found < 0)
              type_error(c->line,
                         "unknown named argument '" + an + "' for " + what);
            if (filled[found])
              type_error(c->line, "duplicate argument for parameter '" + an +
                                      "' in " + what);
            ordered[found] = std::move(c->args[i]);
            filled[found] = true;
          }
        }
        for (size_t j = 0; j < n; ++j) {
          if (!filled[j]) {
            if (defaults.size() > skip_prefix + j && defaults[skip_prefix + j]) {
              ordered[j] = clone_default_expr(defaults[skip_prefix + j],
                                              c->line, def_mod, env);
            } else {
              type_error(c->line, "missing required argument '" +
                                      names[skip_prefix + j] + "' for " + what);
            }
          }
        }
        c->args = std::move(ordered);
        c->arg_names.clear();
      };
      if (auto [et, vidx] = resolve_enum_variant(c->func.get(), c->line); et) {
        reject_named("enum variant '" + et->enum_name + "." +
                     et->variant_names[vidx] + "'");
        const auto& vfields = et->variant_fields[vidx];
        if (c->args.size() != vfields.size())
          type_error(c->line,
                     "wrong arity constructing variant '" + et->enum_name +
                         "." + et->variant_names[vidx] + "'");
        for (size_t i = 0; i < c->args.size(); ++i) {
          auto at = infer_expr(env, c->args[i].get());
          auto ft_i = resolve(vfields[i]);
          if (ft_i->kind == TypeKind::Usize)
            check_usize_arg(at, c->line);
          else if (ft_i->kind == TypeKind::U8)
            check_u8_arg(at, c->line);
          else
            unify(at, vfields[i], c->line);
        }
        return resolve(et);
      }
      std::string qname = callee_name(c->func.get());
      if (!c->arg_names.empty()) {
        static const std::unordered_set<std::string> kBuiltinFns = {
            "is_null", "null", "ptr_to_str", "str_to_ptr", "ptr_to_int",
            "int_to_ptr", "ptr_to_usize", "usize_to_ptr", "ptr_add", "ptr_diff",
            "load_u8", "load_u16", "load_i16", "load_i32", "load_i64",
            "load_f32", "load_f64", "load_usize", "load_ptr",
            "store_u8", "store_u16", "store_i16", "store_i32", "store_i64",
            "store_f32", "store_f64", "store_usize", "store_ptr",
            "array_ptr", "bytes_from_ptr", "u8", "sizeof", "alignof",
            "offsetof", "addr_of",
            "fn_ptr", "dlopen", "dlsym", "dlclose", "dlerror", "print", "len", "has",
            "del", "get", "keys", "values", "cap", "push", "pop", "splice",
            "splice_mut", "str_bytes", "bytes_to_str", "assert", "str",
            "int", "i64", "float"};
        if (kBuiltinFns.count(qname) || find_raw_call_spec(qname))
          reject_named("builtin '" + qname + "'");
      }
      if (qname == "is_null") {
        if (c->args.size() != 1)
          type_error(c->line, "is_null expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::Bool);
      }
      if (qname == "null") {
        if (!c->args.empty())
          type_error(c->line, "null expects no arguments");
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "ptr_to_str") {
        if (c->args.size() != 1)
          type_error(c->line, "ptr_to_str expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::String);
      }
      if (qname == "str_to_ptr") {
        if (c->args.size() != 1)
          type_error(c->line, "str_to_ptr expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::String),
              c->line);
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "ptr_to_int") {
        if (c->args.size() != 1)
          type_error(c->line, "ptr_to_int expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::Int);
      }
      if (qname == "int_to_ptr") {
        if (c->args.size() != 1)
          type_error(c->line, "int_to_ptr expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Int),
              c->line);
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "ptr_to_usize") {
        if (c->args.size() != 1)
          type_error(c->line, "ptr_to_usize expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::Usize);
      }
      if (qname == "usize_to_ptr") {
        if (c->args.size() != 1)
          type_error(c->line, "usize_to_ptr expects one argument");
        check_usize_arg(infer_expr(env, c->args[0].get()), c->line);
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "ptr_add") {
        if (c->args.size() != 2)
          type_error(c->line, "ptr_add expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        check_usize_arg(infer_expr(env, c->args[1].get()), c->line);
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "ptr_diff") {
        if (c->args.size() != 2)
          type_error(c->line, "ptr_diff expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::I64);
      }
      if (qname == "load_u8" || qname == "load_u16" || qname == "load_i16" ||
          qname == "load_i32") {
        if (c->args.size() != 1)
          type_error(c->line, qname + " expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::Int);
      }
      if (qname == "store_u8") {
        if (c->args.size() != 2)
          type_error(c->line, "store_u8 expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        check_u8_arg(infer_expr(env, c->args[1].get()), c->line);
        return Type::make(TypeKind::Void);
      }
      if (qname == "store_u16" || qname == "store_i16" ||
          qname == "store_i32") {
        if (c->args.size() != 2)
          type_error(c->line, qname + " expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Int),
              c->line);
        return Type::make(TypeKind::Void);
      }
      if (qname == "load_i64") {
        if (c->args.size() != 1)
          type_error(c->line, "load_i64 expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::I64);
      }
      if (qname == "store_i64") {
        if (c->args.size() != 2)
          type_error(c->line, "store_i64 expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        auto vt = resolve(infer_expr(env, c->args[1].get()));
        if (vt->kind != TypeKind::Int && vt->kind != TypeKind::I64 &&
            vt->kind != TypeKind::Usize)
          type_error(c->line, "store_i64 expects int, i64, or usize");
        return Type::make(TypeKind::Void);
      }
      if (qname == "load_f32") {
        if (c->args.size() != 1)
          type_error(c->line, "load_f32 expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::Float);
      }
      if (qname == "store_f32") {
        if (c->args.size() != 2)
          type_error(c->line, "store_f32 expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Float),
              c->line);
        return Type::make(TypeKind::Void);
      }
      if (qname == "load_ptr") {
        if (c->args.size() != 1)
          type_error(c->line, "load_ptr expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "store_ptr") {
        if (c->args.size() != 2)
          type_error(c->line, "store_ptr expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::Void);
      }
      if (qname == "load_f64") {
        if (c->args.size() != 1)
          type_error(c->line, "load_f64 expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::Float);
      }
      if (qname == "store_f64") {
        if (c->args.size() != 2)
          type_error(c->line, "store_f64 expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Float),
              c->line);
        return Type::make(TypeKind::Void);
      }
      if (qname == "load_usize") {
        if (c->args.size() != 1)
          type_error(c->line, "load_usize expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::Usize);
      }
      if (qname == "store_usize") {
        if (c->args.size() != 2)
          type_error(c->line, "store_usize expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        check_usize_arg(infer_expr(env, c->args[1].get()), c->line);
        return Type::make(TypeKind::Void);
      }
      if (qname == "array_ptr") {
        if (c->args.size() != 1)
          type_error(c->line, "array_ptr expects one argument");
        auto t = infer_expr(env, c->args[0].get());
        auto arr = Type::make(TypeKind::Array);
        arr->elem = fresh();
        unify(t, arr, c->line);
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "sizeof" || qname == "alignof") {
        if (c->args.size() != 1)
          type_error(c->line, qname + " expects one type argument");
        std::string tname = callee_name(c->args[0].get());
        if (tname != "int" && tname != "i64" && tname != "u8" &&
            tname != "usize" && tname != "float" && tname != "bool" &&
            tname != "str" && tname != "ptr" && !struct_types.count(tname) &&
            (cur_mod_prefix.empty() ||
             !struct_types.count(cur_mod_prefix + tname)) &&
            !find_enum(tname))
          type_error(c->line,
                     qname + " expects a type name (int, i64, u8, usize, float, "
                     "bool, str, ptr, struct, or enum)");
        return Type::make(TypeKind::Usize);
      }
      if (qname == "offsetof") {
        if (c->args.size() != 2)
          type_error(c->line, "offsetof expects (StructType, field_name)");
        std::string tname = callee_name(c->args[0].get());
        std::string fname = callee_name(c->args[1].get());
        auto sit = struct_types.find(tname);
        if (sit == struct_types.end() && !cur_mod_prefix.empty())
          sit = struct_types.find(cur_mod_prefix + tname);
        if (sit == struct_types.end())
          type_error(c->line, "offsetof: unknown struct type '" + tname + "'");
        bool found = false;
        for (const auto& fnm : sit->second->field_names) {
          if (fnm == fname) {
            found = true;
            break;
          }
        }
        if (!found)
          type_error(c->line, "offsetof: struct '" + tname + "' has no field '" +
                                  fname + "'");
        return Type::make(TypeKind::Usize);
      }
      if (qname == "u8") {
        if (c->args.size() != 1)
          type_error(c->line, "u8 expects one argument");
        auto at = resolve(infer_expr(env, c->args[0].get()));
        if (at->kind != TypeKind::Int && at->kind != TypeKind::I64 &&
            at->kind != TypeKind::U8 && at->kind != TypeKind::Usize)
          type_error(c->line, "u8 expects int, i64, u8, or usize");
        return Type::make(TypeKind::U8);
      }
      if (qname == "bytes_from_ptr") {
        if (c->args.size() != 2)
          type_error(c->line, "bytes_from_ptr expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        check_usize_arg(infer_expr(env, c->args[1].get()), c->line);
        auto arr = Type::make(TypeKind::Array);
        arr->elem = Type::make(TypeKind::U8);
        return arr;
      }
      if (qname == "addr_of") {
        if (c->args.size() != 1)
          type_error(c->line, "addr_of expects one argument");
        auto check_lvalue = [&](auto&& self, Expr* target) -> void {
          if (dynamic_cast<Name*>(target)) return;
          if (auto* fg = dynamic_cast<FieldGet*>(target)) {
            self(self, fg->base.get());
            return;
          }
          if (dynamic_cast<Index*>(target)) return;
          type_error(c->line,
                     "addr_of requires a variable, field, or array element");
        };
        check_lvalue(check_lvalue, c->args[0].get());
        auto t = resolve(infer_expr(env, c->args[0].get()));
        if (t->kind == TypeKind::Func)
          type_error(c->line, "addr_of cannot take the address of a function");
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "fn_ptr") {
        if (c->args.size() != 1)
          type_error(c->line, "fn_ptr expects one function argument");
        std::string fname = callee_name(c->args[0].get());
        auto it = env.find(fname);
        if (fname.empty() || it == env.end() || local_names.count(fname) ||
            resolve(it->second)->kind != TypeKind::Func)
          type_error(c->line, "fn_ptr expects a top-level function name");
        if (resolve(it->second)->is_dyn)
          type_error(c->line, "fn_ptr cannot be used on extern dyn def");
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "dlopen") {
        if (c->args.size() != 1)
          type_error(c->line, "dlopen expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::String),
              c->line);
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "dlsym") {
        if (c->args.size() != 2)
          type_error(c->line, "dlsym expects two arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::String),
              c->line);
        return Type::make(TypeKind::Ptr);
      }
      if (qname == "dlclose") {
        if (c->args.size() != 1)
          type_error(c->line, "dlclose expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        return Type::make(TypeKind::Int);
      }
      if (qname == "dlerror") {
        if (!c->args.empty())
          type_error(c->line, "dlerror expects no arguments");
        return Type::make(TypeKind::String);
      }
      if (const RawCallSpec* rc = find_raw_call_spec(qname)) {
        const size_t expected = 1 + rc->params.size();
        if (c->args.size() != expected)
          type_error(c->line, qname + " expects " + std::to_string(expected) +
                                  " arguments");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Ptr),
              c->line);
        for (size_t i = 0; i < rc->params.size(); ++i) {
          auto at = infer_expr(env, c->args[i + 1].get());
          if (rc->params[i] == TypeKind::Usize)
            check_usize_arg(at, c->line);
          else
            unify(at, Type::make(rc->params[i]), c->line);
        }
        return Type::make(rc->ret);
      }
      if (qname == "print") {
        if (c->args.size() != 1)
          type_error(c->line, "print expects one argument");
        auto at = resolve(infer_expr(env, c->args[0].get()));
        if (at->kind == TypeKind::Var) {
          unify(at, Type::make(TypeKind::Int));
          at = resolve(at);
        }
        if (at->kind != TypeKind::Int && at->kind != TypeKind::I64 &&
            at->kind != TypeKind::U8 && at->kind != TypeKind::Usize &&
            at->kind != TypeKind::Float && at->kind != TypeKind::Bool &&
            at->kind != TypeKind::String)
          type_error(c->line, "print unsupported type");
        return Type::make(TypeKind::Void);
      }
      if (qname == "len") {
        if (c->args.size() != 1)
          type_error(c->line, "len expects one argument");
        auto t = infer_expr(env, c->args[0].get());
        auto r = resolve(t);
        if (r->kind == TypeKind::String || r->kind == TypeKind::Map)
          return Type::make(TypeKind::Int);
        auto arr = Type::make(TypeKind::Array);
        arr->elem = fresh();
        unify(t, arr, c->line);
        return Type::make(TypeKind::Int);
      }
      if (qname == "has" || qname == "del") {
        if (c->args.size() != 2)
          type_error(c->line, qname + " expects two arguments (dict, key)");
        auto mt = infer_expr(env, c->args[0].get());
        auto mp = Type::make(TypeKind::Map);
        mp->key = fresh();
        mp->val = fresh();
        unify(mt, mp, c->line);
        auto kr = resolve(mp->key);
        auto kt = infer_expr(env, c->args[1].get());
        if (kr->kind == TypeKind::U8)
          check_u8_arg(kt, c->line);
        else if (kr->kind == TypeKind::Usize)
          check_usize_arg(kt, c->line);
        else
          unify(mp->key, kt, c->line);
        return Type::make(TypeKind::Bool);
      }
      if (qname == "get") {
        if (c->args.size() != 3)
          type_error(c->line,
                     "get expects three arguments (dict, key, default)");
        auto mt = infer_expr(env, c->args[0].get());
        auto mp = Type::make(TypeKind::Map);
        mp->key = fresh();
        mp->val = fresh();
        unify(mt, mp, c->line);
        auto kr = resolve(mp->key);
        auto kt = infer_expr(env, c->args[1].get());
        if (kr->kind == TypeKind::U8)
          check_u8_arg(kt, c->line);
        else if (kr->kind == TypeKind::Usize)
          check_usize_arg(kt, c->line);
        else
          unify(mp->key, kt, c->line);
        auto vr = resolve(mp->val);
        auto dt = infer_expr(env, c->args[2].get());
        if (vr->kind == TypeKind::U8)
          check_u8_arg(dt, c->line);
        else if (vr->kind == TypeKind::Usize)
          check_usize_arg(dt, c->line);
        else
          unify(mp->val, dt, c->line);
        return resolve(mp->val);
      }
      if (qname == "keys" || qname == "values") {
        if (c->args.size() != 1)
          type_error(c->line, qname + " expects one argument (dict)");
        auto mt = infer_expr(env, c->args[0].get());
        auto mp = Type::make(TypeKind::Map);
        mp->key = fresh();
        mp->val = fresh();
        unify(mt, mp, c->line);
        auto arr = Type::make(TypeKind::Array);
        arr->elem = resolve(qname == "keys" ? mp->key : mp->val);
        return arr;
      }
      if (qname == "cap") {
        if (c->args.size() != 1)
          type_error(c->line, "cap expects one argument");
        auto t = infer_expr(env, c->args[0].get());
        auto arr = Type::make(TypeKind::Array);
        arr->elem = fresh();
        unify(t, arr, c->line);
        return Type::make(TypeKind::Int);
      }
      if (qname == "push") {
        if (c->args.size() != 2)
          type_error(c->line, "push expects two arguments (list, value)");
        auto check_lv = [&](auto&& self, Expr* target) -> void {
          if (dynamic_cast<Name*>(target)) return;
          if (auto* fg = dynamic_cast<FieldGet*>(target)) {
            self(self, fg->base.get());
            return;
          }
          if (dynamic_cast<Index*>(target)) return;
          type_error(c->line, "push requires a mutable list variable or field");
        };
        check_lv(check_lv, c->args[0].get());
        auto t = infer_expr(env, c->args[0].get());
        auto arr = Type::make(TypeKind::Array);
        arr->elem = fresh();
        unify(t, arr, c->line);
        auto elem_r = resolve(arr->elem);
        auto val_t = infer_expr(env, c->args[1].get());
        if (elem_r->kind == TypeKind::U8)
          check_u8_arg(val_t, c->line);
        else if (elem_r->kind == TypeKind::Usize)
          check_usize_arg(val_t, c->line);
        else
          unify(arr->elem, val_t, c->line);
        return Type::make(TypeKind::Void);
      }
      if (qname == "pop") {
        if (c->args.size() != 1)
          type_error(c->line, "pop expects one argument (list)");
        auto check_lv = [&](auto&& self, Expr* target) -> void {
          if (dynamic_cast<Name*>(target)) return;
          if (auto* fg = dynamic_cast<FieldGet*>(target)) {
            self(self, fg->base.get());
            return;
          }
          if (dynamic_cast<Index*>(target)) return;
          type_error(c->line, "pop requires a mutable list variable or field");
        };
        check_lv(check_lv, c->args[0].get());
        auto t = infer_expr(env, c->args[0].get());
        auto arr = Type::make(TypeKind::Array);
        arr->elem = fresh();
        unify(t, arr, c->line);
        return resolve(arr->elem);
      }
      if (qname == "splice") {
        if (c->args.size() != 4)
          type_error(c->line,
                     "splice expects four arguments (target, lo, hi, repl)");
        auto t0 = infer_expr(env, c->args[0].get());
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Int),
              c->line);
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::Int),
              c->line);
        auto t3 = infer_expr(env, c->args[3].get());
        if (resolve(t0)->kind == TypeKind::String ||
            resolve(t3)->kind == TypeKind::String) {
          unify(t0, Type::make(TypeKind::String), c->line);
          unify(t3, Type::make(TypeKind::String), c->line);
          return Type::make(TypeKind::String);
        }
        auto arr = Type::make(TypeKind::Array);
        arr->elem = fresh();
        unify(t0, arr, c->line);
        unify(t3, arr, c->line);
        return resolve(arr);
      }
      if (qname == "splice_mut") {
        if (c->args.size() != 4)
          type_error(c->line,
                     "splice_mut expects four arguments (list, lo, hi, repl)");
        auto check_lv = [&](auto&& self, Expr* target) -> void {
          if (dynamic_cast<Name*>(target)) return;
          if (auto* fg = dynamic_cast<FieldGet*>(target)) {
            self(self, fg->base.get());
            return;
          }
          if (dynamic_cast<Index*>(target)) return;
          type_error(c->line,
                     "splice_mut requires a mutable list variable or field");
        };
        check_lv(check_lv, c->args[0].get());
        auto t0 = infer_expr(env, c->args[0].get());
        unify(infer_expr(env, c->args[1].get()), Type::make(TypeKind::Int),
              c->line);
        unify(infer_expr(env, c->args[2].get()), Type::make(TypeKind::Int),
              c->line);
        auto t3 = infer_expr(env, c->args[3].get());
        auto arr = Type::make(TypeKind::Array);
        arr->elem = fresh();
        unify(t0, arr, c->line);
        unify(t3, arr, c->line);
        return Type::make(TypeKind::Void);
      }
      if (qname == "str_bytes") {
        if (c->args.size() != 1)
          type_error(c->line, "str_bytes expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::String),
              c->line);
        auto arr = Type::make(TypeKind::Array);
        arr->elem = Type::make(TypeKind::U8);
        return arr;
      }
      if (qname == "bytes_to_str") {
        if (c->args.size() != 1)
          type_error(c->line, "bytes_to_str expects one argument");
        auto want = Type::make(TypeKind::Array);
        want->elem = Type::make(TypeKind::U8);
        unify(infer_expr(env, c->args[0].get()), want, c->line);
        return Type::make(TypeKind::String);
      }
      if (qname == "assert") {
        if (c->args.size() != 1)
          type_error(c->line, "assert expects one argument");
        unify(infer_expr(env, c->args[0].get()), Type::make(TypeKind::Bool),
              c->line);
        return Type::make(TypeKind::Void);
      }
      if (qname == "str") {
        if (c->args.size() != 1)
          type_error(c->line, "str expects one argument");
        auto at = resolve(infer_expr(env, c->args[0].get()));
        if (at->kind != TypeKind::Int && at->kind != TypeKind::I64 &&
            at->kind != TypeKind::U8 && at->kind != TypeKind::Usize &&
            at->kind != TypeKind::Bool && at->kind != TypeKind::Float &&
            at->kind != TypeKind::String)
          type_error(c->line,
                     "str expects int, i64, u8, usize, float, bool, or str");
        return Type::make(TypeKind::String);
      }
      if (qname == "int") {
        if (c->args.size() != 1)
          type_error(c->line, "int expects one argument");
        auto at = resolve(infer_expr(env, c->args[0].get()));
        if (at->kind != TypeKind::String && at->kind != TypeKind::U8 &&
            at->kind != TypeKind::Usize && at->kind != TypeKind::I64 &&
            at->kind != TypeKind::Float && at->kind != TypeKind::Bool &&
            at->kind != TypeKind::Int)
          type_error(c->line,
                     "int expects str, u8, usize, i64, float, bool, or int");
        return Type::make(TypeKind::Int);
      }
      if (qname == "i64") {
        if (c->args.size() != 1)
          type_error(c->line, "i64 expects one argument");
        auto at = resolve(infer_expr(env, c->args[0].get()));
        if (at->kind != TypeKind::Int && at->kind != TypeKind::I64 &&
            at->kind != TypeKind::U8 && at->kind != TypeKind::Usize &&
            at->kind != TypeKind::Float && at->kind != TypeKind::Bool &&
            at->kind != TypeKind::String)
          type_error(c->line,
                     "i64 expects int, i64, u8, usize, float, bool, or str");
        return Type::make(TypeKind::I64);
      }
      if (qname == "float") {
        if (c->args.size() != 1)
          type_error(c->line, "float expects one argument");
        auto at = resolve(infer_expr(env, c->args[0].get()));
        if (at->kind != TypeKind::Int && at->kind != TypeKind::I64 &&
            at->kind != TypeKind::U8 && at->kind != TypeKind::Usize &&
            at->kind != TypeKind::Float && at->kind != TypeKind::String)
          type_error(c->line,
                     "float expects int, i64, u8, usize, float, or str");
        return Type::make(TypeKind::Float);
      }
      auto sit = struct_types.find(qname);
      if (sit == struct_types.end() && !cur_mod_prefix.empty())
        sit = struct_types.find(cur_mod_prefix + qname);
      if (sit != struct_types.end()) {
        auto st = resolve(sit->second);
        resolve_named(st->field_names, st->field_defaults, st->def_mod_prefix,
                      0, "struct '" + qname + "'");
        if (c->args.size() != st->fields.size())
          type_error(c->line, "wrong arity constructing '" + qname + "'");
        for (size_t i = 0; i < c->args.size(); ++i) {
          auto at = infer_expr(env, c->args[i].get());
          auto ft_i = resolve(st->fields[i]);
          if (ft_i->kind == TypeKind::Usize)
            check_usize_arg(at, c->line);
          else if (ft_i->kind == TypeKind::I64)
            check_i64_arg(at, c->line);
          else if (ft_i->kind == TypeKind::U8)
            check_u8_arg(at, c->line);
          else
            unify(at, st->fields[i], c->line);
        }
        return resolve(st);
      }
      auto it = env.find(qname);
      if (it == env.end() && !cur_mod_prefix.empty())
        it = env.find(cur_mod_prefix + qname);
      if (it == env.end()) {
        // Method call: receiver.method(args...)
        if (auto* fg = dynamic_cast<FieldGet*>(c->func.get())) {
          auto bt = resolve(infer_expr(env, fg->base.get()));
          const std::string& m = fg->field;
          if (bt->kind == TypeKind::Array) {
            if (m == "len" || m == "cap" || m == "push" || m == "pop" ||
                m == "clear" || m == "free")
              reject_named("builtin method '." + m + "'");
            if (m == "len" || m == "cap") {
              if (!c->args.empty())
                type_error(c->line, "." + m + "() expects no arguments");
              return Type::make(TypeKind::Int);
            }
            if (m == "push") {
              if (c->args.size() != 1)
                type_error(c->line, ".push() expects one argument");
              auto vt = infer_expr(env, c->args[0].get());
              auto er = resolve(bt->elem);
              if (er->kind == TypeKind::U8)
                check_u8_arg(vt, c->line);
              else if (er->kind == TypeKind::Usize)
                check_usize_arg(vt, c->line);
              else if (er->kind == TypeKind::I64)
                check_i64_arg(vt, c->line);
              else
                unify(bt->elem, vt, c->line);
              return Type::make(TypeKind::Void);
            }
            if (m == "pop") {
              if (!c->args.empty())
                type_error(c->line, ".pop() expects no arguments");
              return resolve(bt->elem);
            }
            if (m == "clear" || m == "free") {
              if (!c->args.empty())
                type_error(c->line, "." + m + "() expects no arguments");
              return Type::make(TypeKind::Void);
            }
          }
          if (bt->kind == TypeKind::Map) {
            if (m == "len" || m == "has" || m == "del" || m == "get" ||
                m == "keys" || m == "values" || m == "clear" || m == "free")
              reject_named("builtin method '." + m + "'");
            if (m == "len") {
              if (!c->args.empty())
                type_error(c->line, ".len() expects no arguments");
              return Type::make(TypeKind::Int);
            }
            if (m == "has" || m == "del") {
              if (c->args.size() != 1)
                type_error(c->line, "." + m + "() expects one key argument");
              auto kt = infer_expr(env, c->args[0].get());
              auto kr = resolve(bt->key);
              if (kr->kind == TypeKind::U8)
                check_u8_arg(kt, c->line);
              else if (kr->kind == TypeKind::Usize)
                check_usize_arg(kt, c->line);
              else if (kr->kind == TypeKind::I64)
                check_i64_arg(kt, c->line);
              else
                unify(bt->key, kt, c->line);
              return Type::make(TypeKind::Bool);
            }
            if (m == "get") {
              if (c->args.size() != 2)
                type_error(c->line, ".get() expects (key, default)");
              auto kt = infer_expr(env, c->args[0].get());
              auto kr = resolve(bt->key);
              if (kr->kind == TypeKind::U8)
                check_u8_arg(kt, c->line);
              else if (kr->kind == TypeKind::Usize)
                check_usize_arg(kt, c->line);
              else if (kr->kind == TypeKind::I64)
                check_i64_arg(kt, c->line);
              else
                unify(bt->key, kt, c->line);
              auto dt = infer_expr(env, c->args[1].get());
              auto vr = resolve(bt->val);
              if (vr->kind == TypeKind::U8)
                check_u8_arg(dt, c->line);
              else if (vr->kind == TypeKind::Usize)
                check_usize_arg(dt, c->line);
              else if (vr->kind == TypeKind::I64)
                check_i64_arg(dt, c->line);
              else
                unify(bt->val, dt, c->line);
              return resolve(bt->val);
            }
            if (m == "keys") {
              if (!c->args.empty())
                type_error(c->line, ".keys() expects no arguments");
              auto arr = Type::make(TypeKind::Array);
              arr->elem = resolve(bt->key);
              return arr;
            }
            if (m == "values") {
              if (!c->args.empty())
                type_error(c->line, ".values() expects no arguments");
              auto arr = Type::make(TypeKind::Array);
              arr->elem = resolve(bt->val);
              return arr;
            }
            if (m == "clear" || m == "free") {
              if (!c->args.empty())
                type_error(c->line, "." + m + "() expects no arguments");
              return Type::make(TypeKind::Void);
            }
          }
          if (bt->kind == TypeKind::String && m == "len") {
            if (!c->args.empty())
              type_error(c->line, ".len() expects no arguments");
            return Type::make(TypeKind::Int);
          }
          std::string tname;
          if (bt->kind == TypeKind::Struct) tname = bt->struct_name;
          else if (bt->kind == TypeKind::Enum) tname = bt->enum_name;
          if (!tname.empty()) {
            std::string mkey = tname + "." + m;
            auto mit = env.find(mkey);
            if (mit != env.end()) {
              auto ft = resolve(mit->second);
              if (ft->kind != TypeKind::Func)
                type_error(c->line, "'" + mkey + "' is not callable");
              resolve_named(ft->param_names, ft->param_defaults,
                            ft->def_mod_prefix, 1, "method '" + mkey + "'");
              if (ft->params.size() != c->args.size() + 1)
                type_error(c->line, "wrong arity calling method '" + mkey + "'");
              auto is_mut_lval = [&](const Expr* ex) {
                if (auto* nm = dynamic_cast<const Name*>(ex))
                  return const_types.count(nm->id) == 0 &&
                         (cur_mod_prefix.empty() ||
                          const_types.count(cur_mod_prefix + nm->id) == 0);
                return dynamic_cast<const FieldGet*>(ex) != nullptr ||
                       dynamic_cast<const Index*>(ex) != nullptr;
              };
              if (!ft->param_mut.empty() && ft->param_mut[0] &&
                  !is_mut_lval(fg->base.get()))
                type_error(c->line,
                           "method '" + mkey +
                               "' requires a mutable receiver variable or field");
              unify(bt, ft->params[0], c->line);
              for (size_t i = 0; i < c->args.size(); ++i) {
                if (i + 1 < ft->param_mut.size() && ft->param_mut[i + 1] &&
                    !is_mut_lval(c->args[i].get()))
                  type_error(c->line,
                             "mut parameter '" +
                                 (i + 1 < ft->param_names.size()
                                      ? ft->param_names[i + 1]
                                      : std::to_string(i + 1)) +
                                 "' of method '" + mkey +
                                 "' requires a variable, field, or index");
                auto pt = resolve(ft->params[i + 1]);
                TypePtr at;
                if (auto* lam = dynamic_cast<Lambda*>(c->args[i].get());
                    lam && pt->kind == TypeKind::Func)
                  at = infer_lambda(env, lam, pt);
                else
                  at = infer_expr(env, c->args[i].get());
                if (pt->kind == TypeKind::Usize)
                  check_usize_arg(at, c->line);
                else if (pt->kind == TypeKind::I64)
                  check_i64_arg(at, c->line);
                else if (pt->kind == TypeKind::U8)
                  check_u8_arg(at, c->line);
                else
                  unify(at, ft->params[i + 1], c->line);
              }
              return resolve(ft->ret);
            }
          }
        }
        // If c->func is a bare undefined Name, report undefined function.
        if (dynamic_cast<Name*>(c->func.get()))
          type_error(c->line, "undefined function '" + qname + "'");
        // Otherwise, evaluate c->func as a first-class function expression
        // (e.g. ops[0](x), make_adder(10)(5), obj.cb(x), (fn(x) => x)(1)).
        auto ft = resolve(infer_expr(env, c->func.get()));
        if (ft->kind == TypeKind::Var) {
          auto fn_t = Type::make(TypeKind::Func);
          for (size_t i = 0; i < c->args.size(); ++i)
            fn_t->params.push_back(infer_expr(env, c->args[i].get()));
          fn_t->ret = fresh();
          unify(ft, fn_t, c->line);
          return resolve(fn_t->ret);
        }
        if (ft->kind != TypeKind::Func)
          type_error(c->line, "expression of type '" + type_str(ft) +
                                  "' is not callable");
        if (!c->arg_names.empty()) {
          if (ft->param_names.size() == ft->params.size())
            resolve_named(ft->param_names, ft->param_defaults,
                          ft->def_mod_prefix, 0, "function value");
          else
            reject_named("function value");
        }
        if (ft->params.size() != c->args.size())
          type_error(c->line, "wrong arity calling function value");
        for (size_t i = 0; i < c->args.size(); ++i) {
          auto pt = resolve(ft->params[i]);
          TypePtr at;
          if (auto* lam = dynamic_cast<Lambda*>(c->args[i].get());
              lam && pt->kind == TypeKind::Func)
            at = infer_lambda(env, lam, pt);
          else
            at = infer_expr(env, c->args[i].get());
          if (pt->kind == TypeKind::Usize)
            check_usize_arg(at, c->line);
          else if (pt->kind == TypeKind::I64)
            check_i64_arg(at, c->line);
          else if (pt->kind == TypeKind::U8)
            check_u8_arg(at, c->line);
          else
            unify(at, ft->params[i], c->line);
        }
        return resolve(ft->ret);
      }
      auto ft = resolve(it->second);
      if (ft->kind != TypeKind::Func)
        type_error(c->line, "'" + qname + "' is not callable");
      if (ft->is_variadic) {
        reject_named("variadic extern '" + qname + "'");
        if (c->args.size() < ft->params.size())
          type_error(c->line, "too few arguments calling '" + qname + "'");
        for (size_t i = 0; i < ft->params.size(); ++i) {
          auto at = infer_expr(env, c->args[i].get());
          auto pt = resolve(ft->params[i]);
          if (pt->kind == TypeKind::Usize)
            check_usize_arg(at, c->line);
          else if (pt->kind == TypeKind::I64)
            check_i64_arg(at, c->line);
          else if (pt->kind == TypeKind::U8)
            check_u8_arg(at, c->line);
          else
            unify(at, ft->params[i], c->line);
        }
        for (size_t i = ft->params.size(); i < c->args.size(); ++i) {
          auto at = resolve(infer_expr(env, c->args[i].get()));
          if (!ffi_scalar_type(at) && at->kind != TypeKind::Usize)
            type_error(c->line,
                       "variadic extern argument must be int, u8, usize, "
                       "float, bool, str, or ptr");
        }
        return resolve(ft->ret);
      }
      resolve_named(ft->param_names, ft->param_defaults, ft->def_mod_prefix, 0,
                    "'" + qname + "'");
      if (ft->params.size() != c->args.size())
        type_error(c->line, "wrong arity calling '" + qname + "'");
      auto is_mut_lval_fn = [&](const Expr* ex) {
        if (auto* nm = dynamic_cast<const Name*>(ex))
          return const_types.count(nm->id) == 0 &&
                 (cur_mod_prefix.empty() ||
                  const_types.count(cur_mod_prefix + nm->id) == 0);
        return dynamic_cast<const FieldGet*>(ex) != nullptr ||
               dynamic_cast<const Index*>(ex) != nullptr;
      };
      for (size_t i = 0; i < c->args.size(); ++i) {
        if (i < ft->param_mut.size() && ft->param_mut[i] &&
            !is_mut_lval_fn(c->args[i].get()))
          type_error(c->line,
                     "mut parameter '" +
                         (i < ft->param_names.size() ? ft->param_names[i]
                                                     : std::to_string(i + 1)) +
                         "' of '" + qname +
                         "' requires a variable, field, or index");
        auto pt = resolve(ft->params[i]);
        TypePtr at;
        if (auto* lam = dynamic_cast<Lambda*>(c->args[i].get());
            lam && pt->kind == TypeKind::Func)
          at = infer_lambda(env, lam, pt);
        else
          at = infer_expr(env, c->args[i].get());
        if (pt->kind == TypeKind::Usize)
          check_usize_arg(at, c->line);
        else if (pt->kind == TypeKind::I64)
          check_i64_arg(at, c->line);
        else if (pt->kind == TypeKind::U8)
          check_u8_arg(at, c->line);
        else
          unify(at, ft->params[i], c->line);
      }
      return resolve(ft->ret);
    }
    if (auto* fg = dynamic_cast<FieldGet*>(e)) {
      if (auto* nm = dynamic_cast<Name*>(fg->base.get())) {
        std::string qname = nm->id + "." + fg->field;
        auto cit = const_types.find(qname);
        if (cit != const_types.end()) return resolve(cit->second);
        if (!local_names.count(nm->id)) {
          auto fit = env.find(qname);
          if (fit != env.end() && resolve(fit->second)->kind == TypeKind::Func)
            return resolve(fit->second);
        }
      }
      if (auto [et, vidx] = resolve_enum_variant(fg, fg->line); et) {
        if (!et->variant_fields[vidx].empty())
          type_error(fg->line,
                     "enum variant '" + et->enum_name + "." +
                         et->variant_names[vidx] + "' requires " +
                         std::to_string(et->variant_fields[vidx].size()) +
                         " argument(s)");
        return resolve(et);
      }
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
        unify(base_t, match, fg->line);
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
      auto br = resolve(bt);
      if (br->kind == TypeKind::Map) {
        auto kr = resolve(br->key);
        if (kr->kind == TypeKind::U8)
          check_u8_arg(it, ix->line);
        else if (kr->kind == TypeKind::Usize)
          check_usize_arg(it, ix->line);
        else
          unify(br->key, it, ix->line);
        kr = resolve(br->key);
        if (kr->kind != TypeKind::Var && !is_hashable_key_type(kr))
          type_error(ix->line,
                     "dict key type '" + type_str(kr) + "' is not hashable");
        return resolve(br->val);
      }
      unify(it, Type::make(TypeKind::Int), ix->line);
      if (br->kind == TypeKind::String)
        return Type::make(TypeKind::U8);
      auto arr = Type::make(TypeKind::Array);
      arr->elem = fresh();
      unify(bt, arr, ix->line);
      return resolve(arr->elem);
    }
    if (auto* sl = dynamic_cast<Slice*>(e)) {
      auto bt = infer_expr(env, sl->base.get());
      if (sl->start)
        unify(infer_expr(env, sl->start.get()), Type::make(TypeKind::Int),
              sl->line);
      if (sl->end_excl)
        unify(infer_expr(env, sl->end_excl.get()), Type::make(TypeKind::Int),
              sl->line);
      if (resolve(bt)->kind == TypeKind::String)
        return Type::make(TypeKind::String);
      auto arr = Type::make(TypeKind::Array);
      arr->elem = fresh();
      unify(bt, arr, sl->line);
      return resolve(arr);
    }
    if (auto* a = dynamic_cast<ArrayLit*>(e)) {
      auto elem = fresh();
      for (auto& el : a->elems)
        unify(infer_expr(env, el.get()), elem, a->line);
      auto arr = Type::make(TypeKind::Array);
      arr->elem = resolve(elem);
      return arr;
    }
    if (auto* d = dynamic_cast<DictLit*>(e)) {
      auto kt = fresh();
      auto vt = fresh();
      for (auto& [ek, ev] : d->entries) {
        unify(infer_expr(env, ek.get()), kt, d->line);
        unify(infer_expr(env, ev.get()), vt, d->line);
      }
      auto kr = resolve(kt);
      if (kr->kind != TypeKind::Var && !is_hashable_key_type(kr))
        type_error(d->line, "dict key type '" + type_str(kr) +
                                "' is not hashable (expected str, int, u8, "
                                "usize, bool, ptr, or unit enum)");
      auto mp = Type::make(TypeKind::Map);
      mp->key = kr;
      mp->val = resolve(vt);
      return mp;
    }
    if (auto* r = dynamic_cast<Range*>(e)) {
      unify(infer_expr(env, r->start.get()), Type::make(TypeKind::Int),
            r->line);
      unify(infer_expr(env, r->end_excl.get()), Type::make(TypeKind::Int),
            r->line);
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
    if (auto* d = dynamic_cast<Defer*>(s)) {
      check_stmt(env, d->stmt.get(), ret, false);
      return;
    }
    if (auto* e = dynamic_cast<ExprStmt*>(s)) {
      infer_expr(env, e->expr.get());
      return;
    }
    if (auto* l = dynamic_cast<Let*>(s)) {
      if (l->ann) {
        auto want = resolve_ann(l->ann.get(), sl);
        TypePtr got;
        if (auto* lam = dynamic_cast<Lambda*>(l->value.get());
            lam && resolve(want)->kind == TypeKind::Func)
          got = infer_lambda(env, lam, resolve(want));
        else
          got = infer_expr(env, l->value.get());
        if (resolve(want)->kind == TypeKind::Usize)
          check_usize_arg(got, sl);
        else if (resolve(want)->kind == TypeKind::I64)
          check_i64_arg(got, sl);
        else if (resolve(want)->kind == TypeKind::U8)
          check_u8_arg(got, sl);
        else
          unify(want, got, sl);
        env[l->name] = resolve(want);
      } else {
        env[l->name] = resolve(infer_expr(env, l->value.get()));
      }
      local_names.insert(l->name);
      return;
    }
    if (auto* a = dynamic_cast<Assign*>(s)) {
      if (const_types.count(a->name) ||
          (!cur_mod_prefix.empty() && const_types.count(cur_mod_prefix + a->name)))
        type_error(sl, "cannot assign to const '" + a->name + "'");
      if (!env.count(a->name))
        type_error(sl, "assignment to undefined '" + a->name + "'");
      unify(env[a->name], infer_expr(env, a->value.get()), sl);
      return;
    }
    if (auto* a = dynamic_cast<AugAssign*>(s)) {
      if (const_types.count(a->name) ||
          (!cur_mod_prefix.empty() && const_types.count(cur_mod_prefix + a->name)))
        type_error(sl, "cannot assign to const '" + a->name + "'");
      if (!env.count(a->name))
        type_error(sl, "aug-assign to undefined '" + a->name + "'");
      auto t = env[a->name];
      auto vt = infer_expr(env, a->value.get());
      auto r = resolve(t);
      if (r->kind == TypeKind::U8)
        check_u8_arg(vt, sl);
      else if (r->kind == TypeKind::I64)
        check_i64_arg(vt, sl);
      else if (r->kind == TypeKind::Usize)
        check_usize_arg(vt, sl);
      else
        unify(t, vt, sl);
      r = resolve(t);
      bool is_bit = (a->op == "&" || a->op == "|" || a->op == "^" ||
                     a->op == "<<" || a->op == ">>");
      if (is_bit) {
        if (r->kind != TypeKind::Int && r->kind != TypeKind::I64 &&
            r->kind != TypeKind::U8 && r->kind != TypeKind::Usize)
          type_error(sl, a->op + "= requires int, i64, u8, or usize");
      } else {
        if (r->kind != TypeKind::Int && r->kind != TypeKind::I64 &&
            r->kind != TypeKind::Float && r->kind != TypeKind::U8 &&
            r->kind != TypeKind::Usize)
          type_error(sl, "aug-assign requires numeric type");
      }
      return;
    }
    if (auto* a = dynamic_cast<IndexAssign*>(s)) {
      auto bt = infer_expr(env, a->base.get());
      auto br = resolve(bt);
      if (br->kind == TypeKind::Map) {
        auto it = infer_expr(env, a->index.get());
        auto kr = resolve(br->key);
        if (kr->kind == TypeKind::U8)
          check_u8_arg(it, sl);
        else if (kr->kind == TypeKind::Usize)
          check_usize_arg(it, sl);
        else
          unify(br->key, it, sl);
        kr = resolve(br->key);
        if (kr->kind != TypeKind::Var && !is_hashable_key_type(kr))
          type_error(sl, "dict key type '" + type_str(kr) + "' is not hashable");
        auto vr = resolve(br->val);
        auto val_t = infer_expr(env, a->value.get());
        if (vr->kind == TypeKind::U8)
          check_u8_arg(val_t, sl);
        else if (vr->kind == TypeKind::Usize)
          check_usize_arg(val_t, sl);
        else
          unify(br->val, val_t, sl);
        return;
      }
      unify(infer_expr(env, a->index.get()), Type::make(TypeKind::Int), sl);
      auto arr = Type::make(TypeKind::Array);
      arr->elem = fresh();
      unify(bt, arr, sl);
      auto elem_r = resolve(arr->elem);
      auto val_t = infer_expr(env, a->value.get());
      if (elem_r->kind == TypeKind::U8)
        check_u8_arg(val_t, sl);
      else if (elem_r->kind == TypeKind::Usize)
        check_usize_arg(val_t, sl);
      else
        unify(arr->elem, val_t, sl);
      return;
    }
    if (auto* a = dynamic_cast<FieldAssign*>(s)) {
      auto check_lvalue = [&](auto&& self, Expr* target) -> void {
        if (dynamic_cast<Name*>(target)) return;
        if (auto* fg = dynamic_cast<FieldGet*>(target)) {
          self(self, fg->base.get());
          return;
        }
        if (dynamic_cast<Index*>(target)) return;
        type_error(a->line,
                   "field assignment requires a variable, field, or array element");
      };
      check_lvalue(check_lvalue, a->base.get());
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
      unify(bt->fields[idx], infer_expr(env, a->value.get()), a->line);
      if (auto* base_name = dynamic_cast<Name*>(a->base.get()))
        env[base_name->id] = resolve(bt);
      return;
    }
    if (auto* r = dynamic_cast<Return*>(s)) {
      if (!r->value) {
        unify(ret, Type::make(TypeKind::Void), sl);
      } else {
        auto rr = resolve(ret);
        TypePtr vt;
        if (auto* lam = dynamic_cast<Lambda*>(r->value.get());
            lam && rr->kind == TypeKind::Func)
          vt = infer_lambda(env, lam, rr);
        else
          vt = infer_expr(env, r->value.get());
        unify(ret, vt, sl);
      }
      return;
    }
    if (auto* i = dynamic_cast<If*>(s)) {
      unify(infer_expr(env, i->cond.get()), Type::make(TypeKind::Bool), sl);
      for (auto& st : i->then_body) check_stmt(env, st.get(), ret, in_loop);
      for (auto& [c, body] : i->elifs) {
        unify(infer_expr(env, c.get()), Type::make(TypeKind::Bool), c->line);
        for (auto& st : body) check_stmt(env, st.get(), ret, in_loop);
      }
      if (i->has_else)
        for (auto& st : i->else_body) check_stmt(env, st.get(), ret, in_loop);
      return;
    }
    if (auto* m = dynamic_cast<Match*>(s)) {
      auto scrut_t = infer_expr(env, m->scrutinee.get());
      bool has_wildcard = false;
      std::unordered_set<size_t> covered_variants;
      for (auto& arm : m->arms) {
        auto arm_env = env;
        const auto& pat = arm.pat;
        if (pat.kind == PatternKind::Wildcard) {
          has_wildcard = true;
        } else if (pat.kind == PatternKind::Int) {
          auto sr = resolve(scrut_t);
          if (sr->kind == TypeKind::Var) {
            unify(scrut_t, Type::make(TypeKind::Int), pat.line);
          } else if (sr->kind != TypeKind::Int && sr->kind != TypeKind::I64 &&
                     sr->kind != TypeKind::U8 && sr->kind != TypeKind::Usize) {
            type_error(pat.line, "integer pattern cannot match " + type_str(sr));
          }
        } else if (pat.kind == PatternKind::Bool) {
          unify(scrut_t, Type::make(TypeKind::Bool), pat.line);
        } else if (pat.kind == PatternKind::String) {
          unify(scrut_t, Type::make(TypeKind::String), pat.line);
        } else if (pat.kind == PatternKind::Variant) {
          auto et = find_enum(pat.enum_name);
          if (!et)
            type_error(pat.line, "unknown enum '" + pat.enum_name + "'");
          unify(scrut_t, et, pat.line);
          size_t vidx = et->variant_names.size();
          for (size_t i = 0; i < et->variant_names.size(); ++i) {
            if (et->variant_names[i] == pat.variant_name) {
              vidx = i;
              break;
            }
          }
          if (vidx == et->variant_names.size())
            type_error(pat.line, "unknown variant '" + pat.variant_name +
                                     "' on enum '" + et->enum_name + "'");
          const auto& vfields = et->variant_fields[vidx];
          if (pat.bindings.size() != vfields.size())
            type_error(pat.line, "pattern '" + et->enum_name + "." +
                                     pat.variant_name + "' expects " +
                                     std::to_string(vfields.size()) +
                                     " binding(s), got " +
                                     std::to_string(pat.bindings.size()));
          auto saved_arm_locals = local_names;
          for (size_t i = 0; i < pat.bindings.size(); ++i) {
            if (pat.bindings[i] != "_") {
              arm_env[pat.bindings[i]] = resolve(vfields[i]);
              local_names.insert(pat.bindings[i]);
            }
          }
          covered_variants.insert(vidx);
          for (auto& st : arm.body) check_stmt(arm_env, st.get(), ret, in_loop);
          local_names = std::move(saved_arm_locals);
          continue;
        }
        for (auto& st : arm.body) check_stmt(arm_env, st.get(), ret, in_loop);
      }
      auto sr = resolve(scrut_t);
      if (sr->kind == TypeKind::Enum && !has_wildcard) {
        for (size_t i = 0; i < sr->variant_names.size(); ++i) {
          if (!covered_variants.count(i)) {
            type_error(m->line, "non-exhaustive match on enum '" +
                                    sr->enum_name + "': missing variant '" +
                                    sr->variant_names[i] + "'");
          }
        }
      }
      return;
    }
    if (auto* w = dynamic_cast<While*>(s)) {
      unify(infer_expr(env, w->cond.get()), Type::make(TypeKind::Bool), sl);
      for (auto& st : w->body) check_stmt(env, st.get(), ret, true);
      return;
    }
    if (auto* f = dynamic_cast<For*>(s)) {
      if (dynamic_cast<Range*>(f->iterable.get())) {
        infer_expr(env, f->iterable.get());
        env[f->var] = Type::make(TypeKind::Int);
      } else {
        auto it = infer_expr(env, f->iterable.get());
        auto ir = resolve(it);
        if (ir->kind == TypeKind::Map) {
          env[f->var] = resolve(ir->key);
        } else {
          auto arr = Type::make(TypeKind::Array);
          arr->elem = fresh();
          unify(it, arr, sl);
          env[f->var] = resolve(arr->elem);
        }
      }
      local_names.insert(f->var);
      for (auto& st : f->body) check_stmt(env, st.get(), ret, true);
      return;
    }
    type_error(sl, "unknown statement");
  }

 private:
  int next_ = 0;
  std::unordered_map<int, TypePtr> subst_;

  void bind(int id, TypePtr t, int line = 0) {
    t = resolve(t);
    if (t->kind == TypeKind::Var && t->var_id == id) return;
    if (occurs(id, t)) type_error(line, "occurs check failed");
    subst_[id] = t;
  }
};

}  // namespace

std::string type_str(const TypePtr& t) {
  if (!t) return "?";
  switch (t->kind) {
    case TypeKind::Int:
      return "int";
    case TypeKind::I64:
      return "i64";
    case TypeKind::U8:
      return "u8";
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
    case TypeKind::Map:
      return "{" + type_str(t->key) + ": " + type_str(t->val) + "}";
    case TypeKind::Struct:
      return t->struct_name;
    case TypeKind::Enum:
      return t->enum_name;
    case TypeKind::Var:
      return "?" + std::to_string(t->var_id);
    case TypeKind::Func: {
      std::string s = "fn(";
      for (size_t i = 0; i < t->params.size(); ++i) {
        if (i) s += ", ";
        s += type_str(t->params[i]);
      }
      if (t->is_variadic) s += ", ...";
      s += ") -> " + type_str(t->ret);
      return s;
    }
  }
  return "?";
}

TypedProgram typecheck(Program& program, bool require_main) {
  Infer infer;
  TypedProgram out;
  std::unordered_map<std::string, TypePtr> globals;

  auto mod_prefix_of = [&](const std::string& name) -> std::string {
    auto first = name.find('.');
    if (first == std::string::npos) return {};
    std::string head = name.substr(0, first);
    if (infer.struct_types.count(head) || infer.enum_types.count(head))
      return {};
    return name.substr(0, first + 1);
  };

  // Pre-register struct and enum names so fields/variants can reference each other
  for (auto& sd : program.structs) {
    diag::switch_source(sd.source_file);
    if (infer.struct_types.count(sd.name))
      type_error(sd.line, "duplicate struct '" + sd.name + "'");
    auto st = Type::make(TypeKind::Struct);
    st->struct_name = sd.name;
    infer.struct_types[sd.name] = st;
  }
  for (auto& ed : program.enums) {
    diag::switch_source(ed.source_file);
    if (infer.struct_types.count(ed.name))
      type_error(ed.line, "enum '" + ed.name + "' conflicts with a struct");
    if (infer.enum_types.count(ed.name))
      type_error(ed.line, "duplicate enum '" + ed.name + "'");
    auto et = Type::make(TypeKind::Enum);
    et->enum_name = ed.name;
    infer.enum_types[ed.name] = et;
  }

  for (auto& sd : program.structs) {
    diag::switch_source(sd.source_file);
    infer.cur_mod_prefix = mod_prefix_of(sd.name);
    auto st = infer.struct_types[sd.name];
    st->def_mod_prefix = infer.cur_mod_prefix;
    for (auto& fd : sd.fields) {
      st->field_names.push_back(fd.name);
      if (fd.ann)
        st->fields.push_back(infer.resolve_ann(fd.ann.get(), sd.line));
      else
        st->fields.push_back(infer.fresh());
      st->field_defaults.push_back(fd.default_val.get());
    }
  }
  for (auto& ed : program.enums) {
    diag::switch_source(ed.source_file);
    infer.cur_mod_prefix = mod_prefix_of(ed.name);
    auto et = infer.enum_types[ed.name];
    for (auto& vd : ed.variants) {
      et->variant_names.push_back(vd.name);
      std::vector<TypePtr> vf;
      for (auto& ann : vd.fields)
        vf.push_back(infer.resolve_ann(ann.get(), vd.line));
      et->variant_fields.push_back(std::move(vf));
    }
  }

  auto check_const_expr = [&](auto&& self, Expr* e, int line) -> void {
    if (dynamic_cast<IntLit*>(e) || dynamic_cast<FloatLit*>(e) ||
        dynamic_cast<BoolLit*>(e) || dynamic_cast<StringLit*>(e) ||
        dynamic_cast<Name*>(e))
      return;
    if (auto* fg = dynamic_cast<FieldGet*>(e)) {
      if (dynamic_cast<Name*>(fg->base.get())) return;
    }
    if (auto* u = dynamic_cast<UnaryOp*>(e)) {
      self(self, u->operand.get(), line);
      return;
    }
    if (auto* b = dynamic_cast<BinOp*>(e)) {
      self(self, b->left.get(), line);
      self(self, b->right.get(), line);
      return;
    }
    type_error(line, "const initializer must be a constant expression");
  };

  for (auto& cd : program.consts) {
    diag::switch_source(cd.source_file);
    infer.cur_mod_prefix = mod_prefix_of(cd.name);
    if (infer.struct_types.count(cd.name))
      type_error(cd.line, "const '" + cd.name + "' conflicts with a struct");
    if (infer.enum_types.count(cd.name))
      type_error(cd.line, "const '" + cd.name + "' conflicts with an enum");
    if (infer.const_types.count(cd.name))
      type_error(cd.line, "duplicate const '" + cd.name + "'");
    check_const_expr(check_const_expr, cd.value.get(), cd.line);
    auto got = infer.resolve(infer.infer_expr(globals, cd.value.get()));
    TypePtr final_t = got;
    if (cd.ann) {
      auto want = infer.resolve_ann(cd.ann.get(), cd.line);
      if (want->kind == TypeKind::Usize)
        infer.check_usize_arg(got, cd.line);
      else if (want->kind == TypeKind::I64)
        infer.check_i64_arg(got, cd.line);
      else if (want->kind == TypeKind::U8)
        infer.check_u8_arg(got, cd.line);
      else
        infer.unify(want, got, cd.line);
      final_t = infer.resolve(want);
    }
    if (final_t->kind != TypeKind::Int && final_t->kind != TypeKind::I64 &&
        final_t->kind != TypeKind::U8 && final_t->kind != TypeKind::Usize &&
        final_t->kind != TypeKind::Float && final_t->kind != TypeKind::Bool &&
        final_t->kind != TypeKind::String)
      type_error(cd.line,
                 "const type must be int, i64, u8, usize, float, bool, or str");
    infer.const_types[cd.name] = final_t;
    globals[cd.name] = final_t;
    out.const_types[cd.name] = final_t;
    TypedConst tc;
    tc.def = &cd;
    tc.type = final_t;
    out.consts.push_back(tc);
  }

  std::unordered_map<std::string, TypePtr> extern_sym_sigs;
  for (auto& fn : program.funcs) {
    diag::switch_source(fn.source_file);
    infer.cur_mod_prefix = mod_prefix_of(fn.name);
    if (infer.struct_types.count(fn.name))
      type_error(fn.line, "name '" + fn.name + "' conflicts with a struct");
    if (infer.enum_types.count(fn.name))
      type_error(fn.line, "name '" + fn.name + "' conflicts with an enum");
    if (infer.const_types.count(fn.name))
      type_error(fn.line, "name '" + fn.name + "' conflicts with a const");
    if (fn.is_extern) {
      if (fn.name == "main")
        type_error(fn.line, "extern def cannot be named 'main'");
      if (fn.is_dyn) {
        if (compiler_reserved_syms().count(fn.name))
          type_error(fn.line, "extern dyn def name '" + fn.name +
                                  "' conflicts with a compiler/runtime name");
      } else {
        std::string sym = fn.abi_name.empty() ? fn.name : fn.abi_name;
        if (compiler_reserved_syms().count(sym))
          type_error(fn.line, "extern def symbol '" + sym +
                                  "' conflicts with a compiler/runtime name");
      }
      if (!fn.ret_ann)
        type_error(fn.line, "extern def '" + fn.name +
                                    "' requires a return type annotation");
      auto ft = Type::make(TypeKind::Func);
      ft->is_variadic = fn.is_variadic;
      ft->is_dyn = fn.is_dyn;
      ft->ret = infer.resolve_ann(fn.ret_ann.get(), fn.line);
      auto ret_t = infer.resolve(ft->ret);
      if (!ffi_extern_ret_type(ret_t))
        type_error(fn.line, "extern def '" + fn.name +
                                 "' return type must be int, i64, u8, usize, float, bool, str, ptr, or void");
      if (fn.is_dyn) {
        ft->params.push_back(Type::make(TypeKind::Ptr));
        ft->param_names.push_back("");
      }
      for (auto& pd : fn.params) {
        if (!pd.ann)
          type_error(fn.line, "extern def '" + fn.name +
                                      "' requires types on all parameters");
        auto pt = infer.resolve_ann(pd.ann.get(), fn.line);
        auto pr = infer.resolve(pt);
        if (!ffi_scalar_type(pr) && pr->kind != TypeKind::Usize)
          type_error(fn.line, "extern def '" + fn.name +
                                  "' parameters must be int, i64, u8, usize, float, bool, str, or ptr");
        ft->params.push_back(pt);
        ft->param_names.push_back(pd.name);
      }
      if (!fn.is_dyn) {
        std::string sym = fn.abi_name.empty() ? fn.name : fn.abi_name;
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
                      pft->is_variadic == ft->is_variadic &&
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
      }
      globals[fn.name] = ft;
      continue;
    }
    auto ft = Type::make(TypeKind::Func);
    ft->def_mod_prefix = infer.cur_mod_prefix;
    for (auto& pd : fn.params) {
      if (pd.ann)
        ft->params.push_back(infer.resolve_ann(pd.ann.get(), fn.line));
      else
        ft->params.push_back(infer.fresh());
      ft->param_names.push_back(pd.name);
      ft->param_defaults.push_back(pd.default_val.get());
      ft->param_mut.push_back(pd.is_mut);
    }
    if (fn.ret_ann)
      ft->ret = infer.resolve_ann(fn.ret_ann.get(), fn.line);
    else
      ft->ret = infer.fresh();
    globals[fn.name] = ft;
  }

  // Typecheck struct field defaults and function parameter defaults
  for (auto& sd : program.structs) {
    diag::switch_source(sd.source_file);
    infer.cur_mod_prefix = mod_prefix_of(sd.name);
    auto st = infer.struct_types[sd.name];
    auto env = globals;
    infer.local_names.clear();
    for (size_t i = 0; i < sd.fields.size(); ++i) {
      if (!sd.fields[i].default_val) continue;
      auto dt = infer.infer_expr(env, sd.fields[i].default_val.get());
      auto ft_i = infer.resolve(st->fields[i]);
      if (ft_i->kind == TypeKind::Usize)
        infer.check_usize_arg(dt, sd.fields[i].default_val->line);
      else if (ft_i->kind == TypeKind::I64)
        infer.check_i64_arg(dt, sd.fields[i].default_val->line);
      else if (ft_i->kind == TypeKind::U8)
        infer.check_u8_arg(dt, sd.fields[i].default_val->line);
      else
        infer.unify(dt, st->fields[i], sd.fields[i].default_val->line);
    }
  }
  for (auto& fn : program.funcs) {
    if (fn.is_extern) continue;
    diag::switch_source(fn.source_file);
    infer.cur_mod_prefix = mod_prefix_of(fn.name);
    auto ft = globals[fn.name];
    auto env = globals;
    infer.local_names.clear();
    for (size_t i = 0; i < fn.params.size(); ++i) {
      if (!fn.params[i].default_val) continue;
      auto dt = infer.infer_expr(env, fn.params[i].default_val.get());
      auto pt = infer.resolve(ft->params[i]);
      if (pt->kind == TypeKind::Usize)
        infer.check_usize_arg(dt, fn.params[i].default_val->line);
      else if (pt->kind == TypeKind::I64)
        infer.check_i64_arg(dt, fn.params[i].default_val->line);
      else if (pt->kind == TypeKind::U8)
        infer.check_u8_arg(dt, fn.params[i].default_val->line);
      else
        infer.unify(dt, ft->params[i], fn.params[i].default_val->line);
    }
  }

  for (auto& fn : program.funcs) {
    diag::switch_source(fn.source_file);
    infer.cur_mod_prefix = mod_prefix_of(fn.name);
    auto ft = globals[fn.name];
    if (fn.is_extern) {
      TypedFunc tf;
      tf.def = &fn;
      tf.type = ft;
      out.funcs.push_back(tf);
      continue;
    }
    auto env = globals;
    infer.local_names.clear();
    for (size_t i = 0; i < fn.params.size(); ++i) {
      env[fn.params[i].name] = ft->params[i];
      infer.local_names.insert(fn.params[i].name);
    }
    infer.cur_ret_type = ft->ret;
    for (auto& st : fn.body) infer.check_stmt(env, st.get(), ft->ret, false);
    infer.cur_ret_type = nullptr;
    infer.local_names.clear();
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

  for (auto& ed : program.enums) {
    auto et = infer.resolve(infer.enum_types[ed.name]);
    infer.enum_types[ed.name] = et;
    TypedEnum te;
    te.def = &ed;
    te.type = et;
    out.enums.push_back(te);
    out.enum_types[ed.name] = et;
  }

  if (globals.count("main")) {
    auto main_t = infer.resolve(globals["main"]);
    if (main_t->kind != TypeKind::Func || main_t->ret->kind != TypeKind::Int)
      type_error(0, "main must return int");
    if (!main_t->params.empty())
      type_error(0, "main must take no parameters");
  } else if (require_main) {
    type_error(0, "program must define def main()");
  }

  for (auto& [lam_ptr, info] : infer.lambdas) {
    for (auto& p : info.type->params) {
      if (infer.resolve(p)->kind == TypeKind::Var)
        infer.unify(p, Type::make(TypeKind::Int));
    }
    if (infer.resolve(info.type->ret)->kind == TypeKind::Var)
      infer.unify(info.type->ret, Type::make(TypeKind::Void));
    LambdaInfo resolved_info;
    resolved_info.type = infer.resolve(info.type);
    for (auto& [cname, ct] : info.captures) {
      resolved_info.captures.emplace_back(cname, infer.resolve(ct));
    }
    out.lambda_info[lam_ptr] = std::move(resolved_info);
  }

  out.globals = globals;
  return out;
}