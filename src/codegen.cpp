#include "codegen.hpp"
#include "ffi_builtins.hpp"
#include <algorithm>
#include <cstdio>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace {

std::string llvm_struct_ty_name(const std::string& name) {
  if (name.find('.') != std::string::npos) return "%\"" + name + "\"";
  return "%" + name;
}

std::string llvm_fn_name(const std::string& name) {
  if (name.find('.') != std::string::npos) return "@\"" + name + "\"";
  return "@" + name;
}

std::string callee_name(Expr* func) {
  if (auto* fname = dynamic_cast<Name*>(func)) return fname->id;
  if (auto* fg = dynamic_cast<FieldGet*>(func)) {
    std::string b = callee_name(fg->base.get());
    if (!b.empty()) return b + "." + fg->field;
  }
  return {};
}

bool extract_dotted_path_cg(Expr* e, std::vector<std::string>& out) {
  if (auto* nm = dynamic_cast<Name*>(e)) {
    out.push_back(nm->id);
    return true;
  }
  if (auto* fg = dynamic_cast<FieldGet*>(e)) {
    if (!extract_dotted_path_cg(fg->base.get(), out)) return false;
    out.push_back(fg->field);
    return true;
  }
  return false;
}

bool is_unit_enum(const TypePtr& t) {
  for (const auto& vf : t->variant_fields) {
    if (!vf.empty()) return false;
  }
  return true;
}

std::string llvm_type(const TypePtr& t) {
  switch (t->kind) {
    case TypeKind::Int:
      return "i32";
    case TypeKind::I64:
      return "i64";
    case TypeKind::U8:
      return "i8";
    case TypeKind::Usize:
      return "i64";
    case TypeKind::Float:
      return "double";
    case TypeKind::Bool:
      return "i1";
    case TypeKind::String:
      return "ptr";
    case TypeKind::Ptr:
      return "ptr";
    case TypeKind::Array:
      return "%Array";  // {i32 len, i32 cap, ptr data}
    case TypeKind::Map:
      return "ptr";     // MylangMap*
    case TypeKind::Struct:
      return llvm_struct_ty_name(t->struct_name);
    case TypeKind::Enum:
      return is_unit_enum(t) ? "i32" : llvm_struct_ty_name(t->enum_name);
    case TypeKind::Func:
      return "%Closure";
    case TypeKind::Void:
      return "void";
    default:
      throw std::runtime_error("cannot lower type " + type_str(t));
  }
}

std::string llvm_ffi_type(const TypePtr& t) {
  if (t->kind == TypeKind::Bool) return "i32";
  if (t->kind == TypeKind::Usize) return "i64";
  return llvm_type(t);
}

struct LoopCtx {
  std::string cont;
  std::string brk;
};

struct DeferEntry {
  std::string flag;
  Stmt* stmt = nullptr;
  std::unordered_map<std::string, std::pair<std::string, std::string>> locals;
  std::unordered_map<std::string, TypePtr> local_types;
  std::unordered_map<std::string, std::string> array_elem;
};

struct FnGen {
  std::string name;
  std::string source_file;
  bool dbg_enabled = false;
  std::string ret_ty;
  TypePtr ret_type;
  std::unordered_map<std::string, std::pair<std::string, std::string>>
      locals;  // name -> (llvm_ty, slot_or_value)
  std::unordered_map<std::string, std::string> array_elem;  // var -> elem llvm ty
  std::unordered_map<std::string, TypePtr> local_types;     // var -> semantic TypePtr (for maps/arrays)
  std::unordered_set<std::string> boxed_vars;               // captured + mutated locals (heap-boxed)
  int tmp = 0;
  int lab = 0;
  std::vector<std::string> lines;
  bool terminated = false;
  std::vector<LoopCtx> loops;
  std::vector<DeferEntry> defers;

  std::string fresh(const std::string& prefix = "t") {
    return "%" + prefix + std::to_string(tmp++);
  }
  std::string label(const std::string& prefix) {
    return prefix + std::to_string(lab++);
  }
};

class ModuleGen {
 public:
  explicit ModuleGen(const TypedProgram& typed, bool debug_trace = false)
      : typed_(typed), debug_trace_(debug_trace) {
    for (auto& tf : typed_.funcs) {
      sigs_[tf.def->name] = tf.type;
      if (tf.def->is_extern && !tf.def->is_dyn) {
        std::string sym = tf.def->abi_name.empty() ? tf.def->name
                                                    : tf.def->abi_name;
        abi_syms_[tf.def->name] = sym;
        extern_c_syms_.insert(sym);
      }
    }
    for (auto& ts : typed_.structs) structs_[ts.def->name] = ts.type;
    for (auto& te : typed_.enums) enums_[te.def->name] = te.type;
    for (auto& tc : typed_.consts)
      consts_[tc.def->name] = {tc.type, tc.def->value.get()};
    compute_type_sizes();
  }

  std::string emit() {
    for (auto& tf : typed_.funcs) {
      if (!tf.def->is_extern) emit_function(*tf.def, tf.type);
    }

    std::ostringstream out;
    out << "%Array = type { i32, i32, ptr }\n";
    out << "%Closure = type { ptr, ptr }\n";
    for (auto& ts : typed_.structs) {
      out << llvm_struct_ty_name(ts.def->name) << " = type { ";
      for (size_t i = 0; i < ts.type->fields.size(); ++i) {
        if (i) out << ", ";
        out << llvm_type(ts.type->fields[i]);
      }
      out << " }\n";
    }
    for (auto& te : typed_.enums) {
      if (is_unit_enum(te.type)) continue;
      int words = enum_payload_words_[te.def->name];
      out << llvm_struct_ty_name(te.def->name) << " = type { i32, ["
          << words << " x i64] }\n";
    }
    for (auto& td : extra_type_defs_) out << td << "\n";
    auto need_c_sym = [&](const std::string& sym) {
      return extern_c_syms_.count(sym) == 0;
    };
    if (need_c_sym("printf"))
      out << "declare i32 @printf(ptr, ...)\n";
    if (need_c_sym("malloc"))
      out << "declare ptr @malloc(i64)\n";
    if (need_c_sym("memcpy"))
      out << "declare ptr @memcpy(ptr, ptr, i64)\n";
    if (need_c_sym("strlen"))
      out << "declare i64 @strlen(ptr)\n";
    if (need_c_sym("strcmp"))
      out << "declare i32 @strcmp(ptr, ptr)\n";
    if (need_c_sym("exit"))
      out << "declare void @exit(i32)\n";
    if (need_c_sym("snprintf"))
      out << "declare i32 @snprintf(ptr, i64, ptr, ...)\n";
    if (need_c_sym("atoi"))
      out << "declare i32 @atoi(ptr)\n";
    if (need_c_sym("strtod"))
      out << "declare double @strtod(ptr, ptr)\n";
    if (need_c_sym("strtoll"))
      out << "declare i64 @strtoll(ptr, ptr, i32)\n";
    out << "declare void @mylang_init_args(i32, ptr)\n";
    out << "declare ptr @mylang_alloc(i64)\n";
    out << "declare void @mylang_arr_free(ptr)\n";
    out << "declare void @mylang_map_clear(ptr)\n";
    out << "declare void @mylang_map_free(ptr)\n";
    out << "declare ptr @mylang_dlopen(ptr)\n";
    out << "declare ptr @mylang_dlsym(ptr, ptr)\n";
    out << "declare i32 @mylang_dlclose(ptr)\n";
    out << "declare ptr @mylang_dlerror()\n";
    out << "declare void @mylang_ffie_null_abort(ptr)\n";
    out << "declare i32 @mylang_norm_index(i32, i32)\n";
    out << "declare void @mylang_arr_slice(ptr, i32, i32, i32, i32, i32, ptr)\n";
    out << "declare void @mylang_arr_splice(ptr, i32, i32, ptr, i32, ptr)\n";
    out << "declare void @mylang_arr_concat(ptr, ptr, i32, ptr)\n";
    out << "declare ptr @mylang_arr_push_slot(ptr, i32)\n";
    out << "declare ptr @mylang_arr_pop_slot(ptr, i32)\n";
    out << "declare void @mylang_arr_splice_mut(ptr, i32, i32, ptr, i32)\n";
    if (debug_trace_) {
      out << "declare void @mylang_dbg_enter(ptr, ptr, i32)\n";
      out << "declare void @mylang_dbg_leave()\n";
      out << "declare void @mylang_dbg_step(ptr, i32)\n";
      out << "declare void @mylang_dbg_var_int(ptr, i64)\n";
      out << "declare void @mylang_dbg_var_float(ptr, double)\n";
      out << "declare void @mylang_dbg_var_bool(ptr, i32)\n";
      out << "declare void @mylang_dbg_var_str(ptr, ptr)\n";
      out << "declare void @mylang_dbg_var_custom(ptr, ptr, ptr)\n";
      out << "declare void @mylang_dbg_var_ptr(ptr, ptr, ptr)\n";
      out << "declare void @mylang_dbg_var_len(ptr, ptr, i64, i32)\n";
      out << "declare void @mylang_dbg_var_enum(ptr, ptr, i32, ptr)\n";
    }
    out << "declare ptr @mylang_str_slice(ptr, i32, i32, i32, i32)\n";
    out << "declare ptr @mylang_str_splice(ptr, i32, i32, ptr)\n";
    out << "declare i8 @mylang_str_byte_at(ptr, i32)\n";
    out << "declare void @mylang_str_bytes(ptr, ptr)\n";
    out << "declare ptr @mylang_bytes_to_str(ptr)\n";
    if (need_c_sym("mylang_str_contains"))
      out << "declare i32 @mylang_str_contains(ptr, ptr)\n";
    out << "declare ptr @mylang_map_new(i32, i32, i32)\n";
    out << "declare ptr @mylang_map_set_slot(ptr, ptr, i32, i32, i32)\n";
    out << "declare ptr @mylang_map_get_slot(ptr, ptr)\n";
    out << "declare ptr @mylang_map_get_slot_checked(ptr, ptr)\n";
    out << "declare i32 @mylang_map_has(ptr, ptr)\n";
    out << "declare i32 @mylang_map_del(ptr, ptr)\n";
    out << "declare i32 @mylang_map_len(ptr)\n";
    out << "declare void @mylang_map_keys(ptr, ptr)\n";
    out << "declare void @mylang_map_values(ptr, ptr)\n";
    std::unordered_set<std::string> emitted_extern_syms;
    for (auto& tf : typed_.funcs) {
      if (!tf.def->is_extern || tf.def->is_dyn) continue;
      std::string sym =
          tf.def->abi_name.empty() ? tf.def->name : tf.def->abi_name;
      if (emitted_extern_syms.insert(sym).second)
        out << emit_extern_decl(*tf.def, tf.type) << "\n";
    }
    out << "@.fmt.int = private unnamed_addr constant [4 x i8] c\"%d\\0A\\00\"\n";
    out << "@.fmt.i64 = private unnamed_addr constant [6 x i8] c\"%lld\\0A\\00\"\n";
    out << "@.fmt.usize = private unnamed_addr constant [6 x i8] c\"%llu\\0A\\00\"\n";
    out << "@.fmt.float = private unnamed_addr constant [4 x i8] c\"%g\\0A\\00\"\n";
    out << "@.fmt.bool = private unnamed_addr constant [4 x i8] c\"%d\\0A\\00\"\n";
    out << "@.fmt.str = private unnamed_addr constant [4 x i8] c\"%s\\0A\\00\"\n";
    out << "@.fmt.digit = private unnamed_addr constant [3 x i8] c\"%d\\00\"\n";
    out << "@.fmt.i64.d = private unnamed_addr constant [5 x i8] c\"%lld\\00\"\n";
    out << "@.fmt.usize.d = private unnamed_addr constant [5 x i8] c\"%llu\\00\"\n";
    out << "@.fmt.float.g = private unnamed_addr constant [3 x i8] c\"%g\\00\"\n";
    out << "@.msg.assert = private unnamed_addr constant [17 x i8] "
           "c\"assertion failed\\00\"\n";
    out << "@.msg.bounds = private unnamed_addr constant [25 x i8] "
           "c\"array index out of range\\00\"\n";
    for (auto& g : globals_) out << g << "\n";
    for (auto& f : functions_) out << f << "\n";
    return out.str();
  }

 private:
  const TypedProgram& typed_;
  bool debug_trace_ = false;
  std::unordered_map<std::string, TypePtr> sigs_;
  std::unordered_map<std::string, std::string> abi_syms_;
  std::unordered_set<std::string> extern_c_syms_;
  std::unordered_map<std::string, TypePtr> structs_;
  std::unordered_map<std::string, int> struct_bytes_;
  std::unordered_map<std::string, int> struct_aligns_;
  std::unordered_map<std::string, std::unordered_map<std::string, int>>
      struct_field_offsets_;
  std::unordered_map<std::string, TypePtr> enums_;
  std::unordered_map<std::string, std::pair<TypePtr, Expr*>> consts_;
  std::unordered_map<std::string, int> enum_bytes_;
  std::unordered_map<std::string, int> enum_aligns_;
  std::unordered_map<std::string, int> enum_payload_words_;
  std::vector<std::string> globals_;
  std::vector<std::string> functions_;
  std::vector<std::string> extra_type_defs_;
  std::unordered_set<std::string> emitted_thunks_;
  int next_closure_id_ = 0;
  std::unordered_map<std::string, std::pair<std::string, int>> strings_;

  std::pair<std::string, int> mangle_string(const std::string& s) {
    auto it = strings_.find(s);
    if (it != strings_.end()) return it->second;
    int idx = (int)strings_.size();
    std::string name = "@.str." + std::to_string(idx);
    std::ostringstream g;
    g << name << " = private unnamed_addr constant [" << (s.size() + 1)
      << " x i8] c\"";
    for (unsigned char ch : s) {
      char buf[8];
      std::snprintf(buf, sizeof(buf), "\\%02X", ch);
      g << buf;
    }
    g << "\\00\"";
    globals_.push_back(g.str());
    auto p = std::make_pair(name, (int)s.size());
    strings_[s] = p;
    return p;
  }

  std::string llvm_link_name(const std::string& mylang_name) {
    auto it = abi_syms_.find(mylang_name);
    if (it != abi_syms_.end()) return llvm_fn_name(it->second);
    return llvm_fn_name(mylang_name);
  }

  int field_align_bytes(const TypePtr& t) const {
    if (t->kind == TypeKind::Struct) {
      auto it = struct_aligns_.find(t->struct_name);
      if (it != struct_aligns_.end()) return it->second;
    }
    if (t->kind == TypeKind::Enum) {
      auto it = enum_aligns_.find(t->enum_name);
      if (it != enum_aligns_.end()) return it->second;
    }
    int sz = field_size_bytes(t);
    if (sz >= 8) return 8;
    if (sz >= 4) return 4;
    return sz > 0 ? sz : 1;
  }

  int field_size_bytes(const TypePtr& t) const {
    switch (t->kind) {
      case TypeKind::Int:
        return 4;
      case TypeKind::U8:
        return 1;
      case TypeKind::I64:
      case TypeKind::Usize:
        return 8;
      case TypeKind::Float:
        return 8;
      case TypeKind::Bool:
        return 1;
      case TypeKind::String:
      case TypeKind::Ptr:
        return 8;
      case TypeKind::Array:
        return 16;
      case TypeKind::Map:
        return 8;
      case TypeKind::Func:
        return 16;
      case TypeKind::Struct: {
        auto it = struct_bytes_.find(t->struct_name);
        if (it == struct_bytes_.end())
          throw std::runtime_error("unknown struct size for " + t->struct_name);
        return it->second;
      }
      case TypeKind::Enum: {
        auto it = enum_bytes_.find(t->enum_name);
        if (it == enum_bytes_.end())
          throw std::runtime_error("unknown enum size for " + t->enum_name);
        return it->second;
      }
      default:
        throw std::runtime_error("cannot size array of " + type_str(t));
    }
  }

  bool type_size_ready(const TypePtr& t) const {
    if (t->kind == TypeKind::Struct) return struct_bytes_.count(t->struct_name) != 0;
    if (t->kind == TypeKind::Enum) return enum_bytes_.count(t->enum_name) != 0;
    return true;
  }

  void compute_type_sizes() {
    bool progress = true;
    while (progress) {
      progress = false;
      for (auto& ts : typed_.structs) {
        if (struct_bytes_.count(ts.def->name)) continue;
        bool ready = true;
        for (auto& f : ts.type->fields) {
          if (!type_size_ready(f)) {
            ready = false;
            break;
          }
        }
        if (!ready) continue;
        int off = 0;
        int max_al = 1;
        std::unordered_map<std::string, int> foffs;
        for (size_t fi = 0; fi < ts.type->fields.size(); ++fi) {
          auto& f = ts.type->fields[fi];
          int al = field_align_bytes(f);
          int sz = field_size_bytes(f);
          max_al = std::max(max_al, al);
          off = (off + al - 1) / al * al;
          if (fi < ts.type->field_names.size())
            foffs[ts.type->field_names[fi]] = off;
          off += sz;
        }
        off = (off + max_al - 1) / max_al * max_al;
        struct_bytes_[ts.def->name] = off;
        struct_aligns_[ts.def->name] = max_al;
        struct_field_offsets_[ts.def->name] = std::move(foffs);
        progress = true;
      }
      for (auto& te : typed_.enums) {
        if (enum_bytes_.count(te.def->name)) continue;
        if (is_unit_enum(te.type)) {
          enum_bytes_[te.def->name] = 4;
          enum_aligns_[te.def->name] = 4;
          enum_payload_words_[te.def->name] = 0;
          progress = true;
          continue;
        }
        bool ready = true;
        for (auto& vf : te.type->variant_fields) {
          for (auto& f : vf) {
            if (!type_size_ready(f)) {
              ready = false;
              break;
            }
          }
          if (!ready) break;
        }
        if (!ready) continue;
        int max_payload = 0;
        for (auto& vf : te.type->variant_fields) {
          int off = 0;
          int max_al = 1;
          for (auto& f : vf) {
            int al = field_align_bytes(f);
            int sz = field_size_bytes(f);
            max_al = std::max(max_al, al);
            off = (off + al - 1) / al * al;
            off += sz;
          }
          off = (off + max_al - 1) / max_al * max_al;
          max_payload = std::max(max_payload, off);
        }
        int words = std::max(1, (max_payload + 7) / 8);
        enum_payload_words_[te.def->name] = words;
        enum_bytes_[te.def->name] = 8 + 8 * words;
        enum_aligns_[te.def->name] = 8;
        progress = true;
      }
    }
  }

  int elem_byte_size(const std::string& llvm_ty) const {
    if (llvm_ty == "%Closure" || llvm_ty == "%Array") return 16;
    if (llvm_ty == "double") return 8;
    if (llvm_ty == "i64") return 8;
    if (llvm_ty == "ptr") return 8;
    if (llvm_ty == "i32") return 4;
    if (llvm_ty == "i8" || llvm_ty == "i1") return 1;
    for (const auto& [name, sz] : struct_bytes_) {
      if (llvm_struct_ty_name(name) == llvm_ty) return sz;
    }
    for (const auto& [name, sz] : enum_bytes_) {
      if (llvm_struct_ty_name(name) == llvm_ty) return sz;
    }
    return 8;
  }

  void emit_ffie_null_check(FnGen& cg, const std::string& ptr_val,
                            const std::string& ctx) {
    std::string ok = cg.label("ffi.ok");
    std::string bad = cg.label("ffi.bad");
    std::string isnull = cg.fresh();
    cg.lines.push_back("  " + isnull + " = icmp eq ptr " + ptr_val + ", null");
    cg.lines.push_back("  br i1 " + isnull + ", label %" + bad + ", label %" +
                       ok);
    cg.lines.push_back(bad + ":");
    auto [gname, len] = mangle_string(ctx);
    (void)len;
    std::string gp = cg.fresh();
    cg.lines.push_back("  " + gp + " = getelementptr inbounds i8, ptr " +
                       gname + ", i64 0");
    cg.lines.push_back("  call void @mylang_ffie_null_abort(ptr " + gp + ")");
    cg.lines.push_back("  unreachable");
    cg.lines.push_back(ok + ":");
  }

  std::string emit_extern_decl(const FunctionDef& fn, const TypePtr& ft) {
    std::ostringstream d;
    d << "declare " << llvm_ffi_type(ft->ret) << " "
      << llvm_link_name(fn.name) << "(";
    for (size_t i = 0; i < ft->params.size(); ++i) {
      if (i) d << ", ";
      d << llvm_ffi_type(ft->params[i]);
    }
    if (ft->is_variadic) d << ", ...";
    d << ")";
    return d.str();
  }

  static std::string root_var_name(const Expr* e) {
    while (e) {
      if (auto* nm = dynamic_cast<const Name*>(e)) return nm->id;
      if (auto* fg = dynamic_cast<const FieldGet*>(e)) {
        e = fg->base.get();
        continue;
      }
      if (auto* ix = dynamic_cast<const Index*>(e)) {
        e = ix->base.get();
        continue;
      }
      break;
    }
    return "";
  }

  void scan_captures_and_mutations(const Expr* e,
                                   std::unordered_set<std::string>& captured,
                                   std::unordered_set<std::string>& mutated) const {
    if (!e) return;
    if (auto* lam = dynamic_cast<const Lambda*>(e)) {
      auto it = typed_.lambda_info.find(lam);
      if (it != typed_.lambda_info.end()) {
        for (const auto& cap : it->second.captures) captured.insert(cap.first);
      }
      for (const auto& st : lam->body)
        scan_stmt_captures_and_mutations(st.get(), captured, mutated);
      return;
    }
    if (auto* c = dynamic_cast<const Call*>(e)) {
      if (auto* fg = dynamic_cast<const FieldGet*>(c->func.get())) {
        if (fg->field == "push" || fg->field == "pop" || fg->field == "clear" ||
            fg->field == "free") {
          std::string rv = root_var_name(fg->base.get());
          if (!rv.empty()) mutated.insert(rv);
        } else {
          // Conservatively mark receiver if any method with this name takes mut self
          for (const auto& [fn_name, fty] : sigs_) {
            auto dot = fn_name.rfind('.');
            if (dot != std::string::npos && fn_name.substr(dot + 1) == fg->field &&
                fty && !fty->param_mut.empty() && fty->param_mut[0]) {
              std::string rv = root_var_name(fg->base.get());
              if (!rv.empty()) mutated.insert(rv);
              break;
            }
          }
          for (const auto& [fn_name, fty] : sigs_) {
            auto dot = fn_name.rfind('.');
            if (dot != std::string::npos && fn_name.substr(dot + 1) == fg->field &&
                fty) {
              for (size_t i = 0; i < c->args.size(); ++i) {
                if (i + 1 < fty->param_mut.size() && fty->param_mut[i + 1]) {
                  std::string rv = root_var_name(c->args[i].get());
                  if (!rv.empty()) mutated.insert(rv);
                }
              }
            }
          }
        }
      } else if (auto* nm = dynamic_cast<const Name*>(c->func.get())) {
        auto sit = sigs_.find(nm->id);
        if (sit != sigs_.end() && sit->second) {
          for (size_t i = 0; i < c->args.size(); ++i) {
            if (i < sit->second->param_mut.size() && sit->second->param_mut[i]) {
              std::string rv = root_var_name(c->args[i].get());
              if (!rv.empty()) mutated.insert(rv);
            }
          }
        }
      }
      scan_captures_and_mutations(c->func.get(), captured, mutated);
      for (const auto& a : c->args)
        scan_captures_and_mutations(a.get(), captured, mutated);
      return;
    }
    if (auto* u = dynamic_cast<const UnaryOp*>(e)) {
      scan_captures_and_mutations(u->operand.get(), captured, mutated);
    } else if (auto* b = dynamic_cast<const BinOp*>(e)) {
      scan_captures_and_mutations(b->left.get(), captured, mutated);
      scan_captures_and_mutations(b->right.get(), captured, mutated);
    } else if (auto* ix = dynamic_cast<const Index*>(e)) {
      scan_captures_and_mutations(ix->base.get(), captured, mutated);
      scan_captures_and_mutations(ix->index.get(), captured, mutated);
    } else if (auto* sl = dynamic_cast<const Slice*>(e)) {
      scan_captures_and_mutations(sl->base.get(), captured, mutated);
      scan_captures_and_mutations(sl->start.get(), captured, mutated);
      scan_captures_and_mutations(sl->end_excl.get(), captured, mutated);
    } else if (auto* fg = dynamic_cast<const FieldGet*>(e)) {
      scan_captures_and_mutations(fg->base.get(), captured, mutated);
    } else if (auto* tr = dynamic_cast<const TryExpr*>(e)) {
      scan_captures_and_mutations(tr->operand.get(), captured, mutated);
    } else if (auto* gi = dynamic_cast<const GenericInst*>(e)) {
      scan_captures_and_mutations(gi->base.get(), captured, mutated);
    } else if (auto* al = dynamic_cast<const ArrayLit*>(e)) {
      for (const auto& el : al->elems)
        scan_captures_and_mutations(el.get(), captured, mutated);
    } else if (auto* dl = dynamic_cast<const DictLit*>(e)) {
      for (const auto& kv : dl->entries) {
        scan_captures_and_mutations(kv.first.get(), captured, mutated);
        scan_captures_and_mutations(kv.second.get(), captured, mutated);
      }
    } else if (auto* rng = dynamic_cast<const Range*>(e)) {
      scan_captures_and_mutations(rng->start.get(), captured, mutated);
      scan_captures_and_mutations(rng->end_excl.get(), captured, mutated);
    }
  }

  void scan_stmt_captures_and_mutations(
      const Stmt* s, std::unordered_set<std::string>& captured,
      std::unordered_set<std::string>& mutated) const {
    if (!s) return;
    if (auto* es = dynamic_cast<const ExprStmt*>(s)) {
      scan_captures_and_mutations(es->expr.get(), captured, mutated);
    } else if (auto* l = dynamic_cast<const Let*>(s)) {
      scan_captures_and_mutations(l->value.get(), captured, mutated);
    } else if (auto* a = dynamic_cast<const Assign*>(s)) {
      mutated.insert(a->name);
      scan_captures_and_mutations(a->value.get(), captured, mutated);
    } else if (auto* aa = dynamic_cast<const AugAssign*>(s)) {
      mutated.insert(aa->name);
      scan_captures_and_mutations(aa->value.get(), captured, mutated);
    } else if (auto* fa = dynamic_cast<const FieldAssign*>(s)) {
      std::string rv = root_var_name(fa->base.get());
      if (!rv.empty()) mutated.insert(rv);
      scan_captures_and_mutations(fa->base.get(), captured, mutated);
      scan_captures_and_mutations(fa->value.get(), captured, mutated);
    } else if (auto* ia = dynamic_cast<const IndexAssign*>(s)) {
      std::string rv = root_var_name(ia->base.get());
      if (!rv.empty()) mutated.insert(rv);
      scan_captures_and_mutations(ia->base.get(), captured, mutated);
      scan_captures_and_mutations(ia->index.get(), captured, mutated);
      scan_captures_and_mutations(ia->value.get(), captured, mutated);
    } else if (auto* r = dynamic_cast<const Return*>(s)) {
      scan_captures_and_mutations(r->value.get(), captured, mutated);
    } else if (auto* d = dynamic_cast<const Defer*>(s)) {
      scan_stmt_captures_and_mutations(d->stmt.get(), captured, mutated);
    } else if (auto* iff = dynamic_cast<const If*>(s)) {
      scan_captures_and_mutations(iff->cond.get(), captured, mutated);
      for (const auto& st : iff->then_body)
        scan_stmt_captures_and_mutations(st.get(), captured, mutated);
      for (const auto& ef : iff->elifs) {
        scan_captures_and_mutations(ef.first.get(), captured, mutated);
        for (const auto& st : ef.second)
          scan_stmt_captures_and_mutations(st.get(), captured, mutated);
      }
      for (const auto& st : iff->else_body)
        scan_stmt_captures_and_mutations(st.get(), captured, mutated);
    } else if (auto* w = dynamic_cast<const While*>(s)) {
      scan_captures_and_mutations(w->cond.get(), captured, mutated);
      for (const auto& st : w->body)
        scan_stmt_captures_and_mutations(st.get(), captured, mutated);
    } else if (auto* f = dynamic_cast<const For*>(s)) {
      scan_captures_and_mutations(f->iterable.get(), captured, mutated);
      for (const auto& st : f->body)
        scan_stmt_captures_and_mutations(st.get(), captured, mutated);
    } else if (auto* m = dynamic_cast<const Match*>(s)) {
      scan_captures_and_mutations(m->scrutinee.get(), captured, mutated);
      for (const auto& arm : m->arms) {
        for (const auto& st : arm.body)
          scan_stmt_captures_and_mutations(st.get(), captured, mutated);
      }
    }
  }

  void compute_boxed_vars(const std::vector<StmtPtr>& body,
                          std::unordered_set<std::string>& out) const {
    std::unordered_set<std::string> captured, mutated;
    for (const auto& st : body)
      scan_stmt_captures_and_mutations(st.get(), captured, mutated);
    for (const auto& v : captured) {
      if (mutated.count(v)) out.insert(v);
    }
  }

  bool should_debug_fn(const FunctionDef& fn) const {
    if (!debug_trace_ || fn.is_extern) return false;
    if (fn.source_file.find("/lib/") != std::string::npos ||
        fn.source_file.find("\\lib\\") != std::string::npos) {
      return false;
    }
    return true;
  }

  std::string emit_cstr_ptr(FnGen& cg, const std::string& s) {
    auto [gname, len] = mangle_string(s);
    (void)len;
    std::string p = cg.fresh();
    cg.lines.push_back("  " + p + " = getelementptr inbounds i8, ptr " + gname +
                       ", i64 0");
    return p;
  }

  static std::string dbg_short_type(const std::string& raw) {
    if (raw.rfind("lib.", 0) == 0) return raw.substr(4);
    return raw;
  }

  TypePtr resolve_dbg_sem_type(const std::string& ty, const TypePtr& sem_ty) {
    if (sem_ty) return sem_ty;
    if (ty.size() > 1 && ty[0] == '%' && ty != "%Array" && ty != "%Closure") {
      std::string nm = ty.substr(1);
      if (nm.size() >= 2 && nm.front() == '"' && nm.back() == '"') {
        nm = nm.substr(1, nm.size() - 2);
      }
      auto sit = typed_.struct_types.find(nm);
      if (sit != typed_.struct_types.end()) return sit->second;
      auto eit = typed_.enum_types.find(nm);
      if (eit != typed_.enum_types.end()) return eit->second;
    }
    return nullptr;
  }

  void emit_dbg_var(FnGen& cg, const std::string& name, const std::string& ty,
                    const std::string& val, const TypePtr& sem_ty_in = nullptr,
                    int depth = 0) {
    if (!cg.dbg_enabled || name.empty()) return;
    TypePtr sem_ty = resolve_dbg_sem_type(ty, sem_ty_in);

    if (sem_ty && sem_ty->kind == TypeKind::Enum) {
      std::string np = emit_cstr_ptr(cg, name);
      std::string en = emit_cstr_ptr(cg, dbg_short_type(sem_ty->enum_name));
      std::string csv;
      for (size_t i = 0; i < sem_ty->variant_names.size(); ++i) {
        if (i > 0) csv += ",";
        csv += sem_ty->variant_names[i];
      }
      std::string vp = emit_cstr_ptr(cg, csv);
      std::string tag = val;
      if (ty != "i32") {
        tag = cg.fresh();
        cg.lines.push_back("  " + tag + " = extractvalue " + ty + " " + val +
                           ", 0");
      }
      cg.lines.push_back("  call void @mylang_dbg_var_enum(ptr " + np +
                         ", ptr " + en + ", i32 " + tag + ", ptr " + vp + ")");
      return;
    }

    if (ty == "i32") {
      std::string np = emit_cstr_ptr(cg, name);
      std::string ext = cg.fresh();
      cg.lines.push_back("  " + ext + " = sext i32 " + val + " to i64");
      cg.lines.push_back("  call void @mylang_dbg_var_int(ptr " + np +
                         ", i64 " + ext + ")");
    } else if (ty == "i64") {
      std::string np = emit_cstr_ptr(cg, name);
      cg.lines.push_back("  call void @mylang_dbg_var_int(ptr " + np +
                         ", i64 " + val + ")");
    } else if (ty == "i8") {
      std::string np = emit_cstr_ptr(cg, name);
      std::string ext = cg.fresh();
      cg.lines.push_back("  " + ext + " = zext i8 " + val + " to i64");
      cg.lines.push_back("  call void @mylang_dbg_var_int(ptr " + np +
                         ", i64 " + ext + ")");
    } else if (ty == "double") {
      std::string np = emit_cstr_ptr(cg, name);
      cg.lines.push_back("  call void @mylang_dbg_var_float(ptr " + np +
                         ", double " + val + ")");
    } else if (ty == "i1") {
      std::string np = emit_cstr_ptr(cg, name);
      std::string ext = cg.fresh();
      cg.lines.push_back("  " + ext + " = zext i1 " + val + " to i32");
      cg.lines.push_back("  call void @mylang_dbg_var_bool(ptr " + np +
                         ", i32 " + ext + ")");
    } else if (ty == "ptr" && sem_ty && sem_ty->kind == TypeKind::String) {
      std::string np = emit_cstr_ptr(cg, name);
      cg.lines.push_back("  call void @mylang_dbg_var_str(ptr " + np +
                         ", ptr " + val + ")");
    } else if (ty == "ptr" && sem_ty && sem_ty->kind == TypeKind::Map) {
      std::string np = emit_cstr_ptr(cg, name);
      std::string tn = emit_cstr_ptr(cg, dbg_short_type(type_str(sem_ty)));
      std::string ml = cg.fresh();
      std::string ext = cg.fresh();
      cg.lines.push_back("  " + ml + " = call i32 @mylang_map_len(ptr " + val +
                         ")");
      cg.lines.push_back("  " + ext + " = sext i32 " + ml + " to i64");
      cg.lines.push_back("  call void @mylang_dbg_var_len(ptr " + np +
                         ", ptr " + tn + ", i64 " + ext + ", i32 1)");
    } else if (ty == "ptr") {
      std::string np = emit_cstr_ptr(cg, name);
      std::string tn = emit_cstr_ptr(cg, "ptr");
      cg.lines.push_back("  call void @mylang_dbg_var_ptr(ptr " + np +
                         ", ptr " + tn + ", ptr " + val + ")");
    } else if (ty == "%Array") {
      std::string np = emit_cstr_ptr(cg, name);
      std::string tlabel =
          sem_ty ? dbg_short_type(type_str(sem_ty)) : std::string("array");
      std::string tn = emit_cstr_ptr(cg, tlabel);
      std::string al = cg.fresh();
      std::string ext = cg.fresh();
      cg.lines.push_back("  " + al + " = extractvalue %Array " + val + ", 0");
      cg.lines.push_back("  " + ext + " = sext i32 " + al + " to i64");
      cg.lines.push_back("  call void @mylang_dbg_var_len(ptr " + np +
                         ", ptr " + tn + ", i64 " + ext + ", i32 0)");
    } else if (ty == "%Closure") {
      std::string np = emit_cstr_ptr(cg, name);
      std::string tn = emit_cstr_ptr(cg, "fn");
      std::string vs = emit_cstr_ptr(cg, "<fn>");
      cg.lines.push_back("  call void @mylang_dbg_var_custom(ptr " + np +
                         ", ptr " + tn + ", ptr " + vs + ")");
    } else if (sem_ty && sem_ty->kind == TypeKind::Struct) {
      std::string np = emit_cstr_ptr(cg, name);
      std::string sn = emit_cstr_ptr(cg, dbg_short_type(sem_ty->struct_name));
      size_t nfields = sem_ty->field_names.size();
      std::string summary = "{" + std::to_string(nfields) +
                            (nfields == 1 ? " field}" : " fields}");
      std::string vs = emit_cstr_ptr(cg, summary);
      cg.lines.push_back("  call void @mylang_dbg_var_custom(ptr " + np +
                         ", ptr " + sn + ", ptr " + vs + ")");
      if (depth < 2) {
        size_t lim = nfields < 16 ? nfields : 16;
        for (size_t fi = 0; fi < lim; ++fi) {
          if (fi >= sem_ty->fields.size()) break;
          std::string fty = llvm_type(sem_ty->fields[fi]);
          std::string fval = cg.fresh();
          cg.lines.push_back("  " + fval + " = extractvalue " + ty + " " + val +
                             ", " + std::to_string(fi));
          emit_dbg_var(cg, name + "." + sem_ty->field_names[fi], fty, fval,
                       sem_ty->fields[fi], depth + 1);
        }
      }
    }
  }

  void emit_function(FunctionDef& fn, TypePtr ft) {
    val_types_.clear();
    array_elem_ty_.clear();
    FnGen cg;
    cg.name = fn.name;
    cg.source_file = fn.source_file;
    cg.dbg_enabled = should_debug_fn(fn);
    cg.ret_type = ft->ret;
    cg.ret_ty = llvm_type(ft->ret);
    compute_boxed_vars(fn.body, cg.boxed_vars);

    std::ostringstream hdr;
    if (fn.name == "main" && fn.params.empty()) {
      hdr << "define " << cg.ret_ty << " @main(i32 %__argc, ptr %__argv) {";
      cg.lines.push_back(hdr.str());
      cg.lines.push_back("fn.entry:");
      cg.lines.push_back(
          "  call void @mylang_init_args(i32 %__argc, ptr %__argv)");
    } else {
      hdr << "define " << cg.ret_ty << " " << llvm_fn_name(fn.name) << "(";
      for (size_t i = 0; i < fn.params.size(); ++i) {
        if (i) hdr << ", ";
        std::string pname = fn.params[i].name;
        std::string ty = llvm_type(ft->params[i]);
        if (fn.params[i].is_mut) {
          std::string slot = "%loc." + pname;
          hdr << "ptr " << slot;
          cg.locals[pname] = {ty, slot};
        } else {
          hdr << ty << " %" << pname;
          cg.locals[pname] = {ty, "%" + pname};
        }
        cg.local_types[pname] = ft->params[i];
        if (ft->params[i]->kind == TypeKind::Array) {
          cg.array_elem[pname] = llvm_type(ft->params[i]->elem);
        }
      }
      hdr << ") {";
      cg.lines.push_back(hdr.str());
      cg.lines.push_back("fn.entry:");
      for (size_t i = 0; i < fn.params.size(); ++i) {
        const std::string& pname = fn.params[i].name;
        if (!fn.params[i].is_mut && cg.boxed_vars.count(pname)) {
          ensure_local(cg, pname, llvm_type(ft->params[i]));
        }
      }
    }

    if (cg.dbg_enabled) {
      std::string fp = emit_cstr_ptr(cg, fn.name);
      std::string sp = emit_cstr_ptr(cg, fn.source_file);
      cg.lines.push_back("  call void @mylang_dbg_enter(ptr " + fp + ", ptr " +
                         sp + ", i32 " + std::to_string(fn.line) + ")");
      if (!(fn.name == "main" && fn.params.empty())) {
        for (size_t i = 0; i < fn.params.size(); ++i) {
          const std::string& pname = fn.params[i].name;
          std::string ty = llvm_type(ft->params[i]);
          if (fn.params[i].is_mut) {
            std::string ld = cg.fresh();
            cg.lines.push_back("  " + ld + " = load " + ty + ", ptr %loc." +
                               pname);
            emit_dbg_var(cg, pname, ty, ld, ft->params[i]);
          } else {
            emit_dbg_var(cg, pname, ty, "%" + pname, ft->params[i]);
          }
        }
      }
    }

    for (auto& st : fn.body) {
      if (cg.terminated) break;
      emit_stmt(cg, st.get());
    }
    if (!cg.terminated) {
      emit_defers(cg);
      if (cg.dbg_enabled) {
        cg.lines.push_back("  call void @mylang_dbg_leave()");
      }
      if (cg.ret_ty == "void")
        cg.lines.push_back("  ret void");
      else if (cg.ret_ty == "ptr")
        cg.lines.push_back("  ret ptr null");
      else if (cg.ret_ty == "double")
        cg.lines.push_back("  ret double 0.0");
      else if (!cg.ret_ty.empty() && cg.ret_ty[0] == '%')
        cg.lines.push_back("  ret " + cg.ret_ty + " zeroinitializer");
      else
        cg.lines.push_back("  ret " + cg.ret_ty + " 0");
    }
    cg.lines.push_back("}");
    std::ostringstream body;
    for (auto& l : cg.lines) body << l << "\n";
    functions_.push_back(body.str());
  }

  void hoist_alloca(FnGen& cg, const std::string& slot, const std::string& ty) {
    cg.lines.insert(cg.lines.begin() + 2, "  " + slot + " = alloca " + ty);
  }

  std::string mod_prefix_of(const FnGen& cg) const {
    auto dot = cg.name.find('.');
    if (dot == std::string::npos) return {};
    std::string head = cg.name.substr(0, dot);
    if (structs_.count(head) || enums_.count(head)) return {};
    return head + ".";
  }

  TypePtr find_enum_cg(const FnGen& cg, const std::string& name) const {
    auto it = enums_.find(name);
    if (it != enums_.end()) return it->second;
    std::string mp = mod_prefix_of(cg);
    if (!mp.empty()) {
      auto mit = enums_.find(mp + name);
      if (mit != enums_.end()) return mit->second;
    }
    return nullptr;
  }

  std::pair<TypePtr, size_t> resolve_enum_variant_cg(const FnGen& cg,
                                                     Expr* e) const {
    std::vector<std::string> parts;
    if (!extract_dotted_path_cg(e, parts)) return {nullptr, 0};
    TypePtr et;
    std::string vname;
    if (parts.size() == 2) {
      et = find_enum_cg(cg, parts[0]);
      vname = parts[1];
    } else if (parts.size() == 3) {
      et = find_enum_cg(cg, parts[0] + "." + parts[1]);
      vname = parts[2];
    }
    if (!et) return {nullptr, 0};
    for (size_t i = 0; i < et->variant_names.size(); ++i) {
      if (et->variant_names[i] == vname) return {et, i};
    }
    return {nullptr, 0};
  }

  std::string variant_payload_struct_ty(
      const std::vector<TypePtr>& fields) const {
    std::ostringstream os;
    os << "{ ";
    for (size_t i = 0; i < fields.size(); ++i) {
      if (i) os << ", ";
      os << llvm_type(fields[i]);
    }
    os << " }";
    return os.str();
  }

  std::pair<std::string, std::string> emit_enum_construct(
      FnGen& cg, const TypePtr& et, size_t vidx,
      const std::vector<ExprPtr>& args) {
    if (is_unit_enum(et)) {
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = add i32 0, " + std::to_string(vidx));
      val_types_[r] = et;
      return {"i32", r};
    }
    std::string ety = llvm_struct_ty_name(et->enum_name);
    std::string slot = "%enum.tmp." + std::to_string(cg.tmp++);
    hoist_alloca(cg, slot, ety);
    cg.lines.push_back("  store " + ety + " zeroinitializer, ptr " + slot);
    std::string tagp = cg.fresh();
    cg.lines.push_back("  " + tagp + " = getelementptr inbounds " + ety +
                       ", ptr " + slot + ", i32 0, i32 0");
    cg.lines.push_back("  store i32 " + std::to_string(vidx) + ", ptr " + tagp);
    if (!args.empty()) {
      const auto& vfields = et->variant_fields[vidx];
      std::string payp = cg.fresh();
      cg.lines.push_back("  " + payp + " = getelementptr inbounds " + ety +
                         ", ptr " + slot + ", i32 0, i32 1");
      std::string pty = variant_payload_struct_ty(vfields);
      for (size_t i = 0; i < args.size(); ++i) {
        auto [aty, aval] = emit_expr(cg, args[i].get());
        std::string fty = llvm_type(vfields[i]);
        if (fty == "i64" && aty == "i32") {
          std::string z = cg.fresh();
          cg.lines.push_back("  " + z + " = zext i32 " + aval + " to i64");
          aval = z;
        } else if (fty == "i8" && aty == "i32") {
          std::string t = cg.fresh();
          cg.lines.push_back("  " + t + " = trunc i32 " + aval + " to i8");
          aval = t;
        }
        std::string fp = cg.fresh();
        cg.lines.push_back("  " + fp + " = getelementptr inbounds " + pty +
                           ", ptr " + payp + ", i32 0, i32 " +
                           std::to_string(i));
        cg.lines.push_back("  store " + fty + " " + aval + ", ptr " + fp);
      }
    }
    std::string res = cg.fresh();
    cg.lines.push_back("  " + res + " = load " + ety + ", ptr " + slot);
    return {ety, res};
  }

  std::string ensure_local(FnGen& cg, const std::string& name,
                           const std::string& ty) {
    bool is_boxed = cg.boxed_vars.count(name) != 0;
    auto alloc_line = [&](const std::string& slot) {
      if (is_boxed) {
        int sz = std::max(8, elem_byte_size(ty));
        return "  " + slot + " = call ptr @mylang_alloc(i64 " +
               std::to_string(sz) + ")";
      }
      return "  " + slot + " = alloca " + ty;
    };
    auto it = cg.locals.find(name);
    if (it != cg.locals.end()) {
      if (!it->second.second.starts_with("%loc.")) {
        // promote param to slot in entry block so it dominates all branches
        std::string slot = "%loc." + name;
        std::string init_a = alloc_line(slot);
        std::string init_s =
            "  store " + ty + " " + it->second.second + ", ptr " + slot;
        cg.lines.insert(cg.lines.begin() + 2, {init_a, init_s});
        it->second = {ty, slot};
        return slot;
      }
      return it->second.second;
    }
    std::string slot = "%loc." + name;
    cg.lines.insert(cg.lines.begin() + 2, alloc_line(slot));
    cg.locals[name] = {ty, slot};
    return slot;
  }

  void emit_defers(FnGen& cg) {
    for (size_t i = cg.defers.size(); i > 0; --i) {
      auto& entry = cg.defers[i - 1];
      std::string run_l = cg.label("defer.run");
      std::string skip_l = cg.label("defer.done");
      std::string act = cg.fresh();
      cg.lines.push_back("  " + act + " = load i1, ptr " + entry.flag);
      cg.lines.push_back("  br i1 " + act + ", label %" + run_l + ", label %" +
                         skip_l);
      cg.lines.push_back(run_l + ":");
      cg.terminated = false;
      auto saved_locals = std::move(cg.locals);
      auto saved_local_types = std::move(cg.local_types);
      auto saved_array_elem = std::move(cg.array_elem);
      cg.locals = entry.locals;
      cg.local_types = entry.local_types;
      cg.array_elem = entry.array_elem;
      emit_stmt(cg, entry.stmt);
      cg.locals = std::move(saved_locals);
      cg.local_types = std::move(saved_local_types);
      cg.array_elem = std::move(saved_array_elem);
      if (!cg.terminated) cg.lines.push_back("  br label %" + skip_l);
      cg.terminated = false;
      cg.lines.push_back(skip_l + ":");
    }
  }

  std::pair<std::string, std::string> emit_const_ref(FnGen& cg,
                                                     const std::string& cname) {
    auto it = consts_.find(cname);
    if (it == consts_.end())
      throw std::runtime_error("unknown const '" + cname + "'");
    auto [ct, expr] = it->second;
    std::string saved_fn = cg.name;
    auto dot = cname.rfind('.');
    if (dot != std::string::npos) cg.name = cname;
    auto [ety, eval] = emit_expr(cg, expr);
    cg.name = saved_fn;
    std::string want_ty = llvm_type(ct);
    if (ety == "i32" && want_ty == "i64") {
      std::string z = cg.fresh();
      if (ct->kind == TypeKind::I64) {
        cg.lines.push_back("  " + z + " = sext i32 " + eval + " to i64");
        val_types_[z] = ct;
      } else {
        cg.lines.push_back("  " + z + " = zext i32 " + eval + " to i64");
      }
      return {"i64", z};
    }
    if (ct->kind == TypeKind::I64) val_types_[eval] = ct;
    if (ety == "i32" && want_ty == "i8") {
      std::string tr = cg.fresh();
      cg.lines.push_back("  " + tr + " = trunc i32 " + eval + " to i8");
      return {"i8", tr};
    }
    if (ety == "i32" && want_ty == "double") {
      std::string fp = cg.fresh();
      cg.lines.push_back("  " + fp + " = sitofp i32 " + eval + " to double");
      return {"double", fp};
    }
    return {ety, eval};
  }

  std::pair<std::string, std::string> load_var(FnGen& cg,
                                              const std::string& name) {
    auto it = cg.locals.find(name);
    if (it == cg.locals.end())
      throw std::runtime_error("unknown variable '" + name + "'");
    auto [ty, slot] = it->second;
    if (!slot.starts_with("%loc.")) {
      auto lt = cg.local_types.find(name);
      if (lt != cg.local_types.end() && lt->second)
        val_types_[slot] = lt->second;
      return {ty, slot};
    }
    std::string v = cg.fresh();
    cg.lines.push_back("  " + v + " = load " + ty + ", ptr " + slot);
    auto lt = cg.local_types.find(name);
    if (lt != cg.local_types.end() && lt->second) val_types_[v] = lt->second;
    return {ty, v};
  }

  bool is_signed_i64(const std::string& v) const {
    auto it = val_types_.find(v);
    return it != val_types_.end() && it->second &&
           it->second->kind == TypeKind::I64;
  }

  TypePtr type_from_ann(const FnGen& cg, const TypeAnn* a) const {
    if (!a) return nullptr;
    if (a->is_func) {
      auto t = Type::make(TypeKind::Func);
      for (const auto& fp : a->fn_params)
        t->params.push_back(type_from_ann(cg, fp.get()));
      t->ret = a->fn_ret ? type_from_ann(cg, a->fn_ret.get())
                         : Type::make(TypeKind::Void);
      return t;
    }
    if (a->elem) {
      auto t = Type::make(TypeKind::Array);
      t->elem = type_from_ann(cg, a->elem.get());
      return t;
    }
    if (a->key && a->val) {
      auto t = Type::make(TypeKind::Map);
      t->key = type_from_ann(cg, a->key.get());
      t->val = type_from_ann(cg, a->val.get());
      return t;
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
    auto sit = structs_.find(a->name);
    if (sit != structs_.end()) return sit->second;
    std::string mp = mod_prefix_of(cg);
    if (!mp.empty()) {
      auto msit = structs_.find(mp + a->name);
      if (msit != structs_.end()) return msit->second;
    }
    if (auto et = find_enum_cg(cg, a->name)) return et;
    return nullptr;
  }

  TypePtr type_from_llvm_ty(const std::string& ty) const {
    if (ty == "i32") return Type::make(TypeKind::Int);
    if (ty == "i8") return Type::make(TypeKind::U8);
    if (ty == "i64") return Type::make(TypeKind::Usize);
    if (ty == "double") return Type::make(TypeKind::Float);
    if (ty == "i1") return Type::make(TypeKind::Bool);
    if (ty == "ptr") return Type::make(TypeKind::String);
    if (ty == "%Array") {
      auto t = Type::make(TypeKind::Array);
      t->elem = Type::make(TypeKind::Int);
      return t;
    }
    for (const auto& [sn, st] : structs_) {
      if (llvm_struct_ty_name(sn) == ty) return st;
    }
    for (const auto& [en, et] : enums_) {
      if (llvm_struct_ty_name(en) == ty) return et;
    }
    return Type::make(TypeKind::Int);
  }

  TypePtr resolve_map_type(const FnGen& cg, Expr* e,
                           const std::string& val) const {
    if (!val.empty()) {
      auto it = val_types_.find(val);
      if (it != val_types_.end() && it->second &&
          it->second->kind == TypeKind::Map)
        return it->second;
    }
    if (auto* nm = dynamic_cast<Name*>(e)) {
      auto it = cg.local_types.find(nm->id);
      if (it != cg.local_types.end() && it->second &&
          it->second->kind == TypeKind::Map)
        return it->second;
    }
    if (auto* fg = dynamic_cast<FieldGet*>(e)) {
      for (const auto& [sn, st] : structs_) {
        (void)sn;
        for (size_t i = 0; i < st->field_names.size(); ++i) {
          if (st->field_names[i] == fg->field &&
              st->fields[i]->kind == TypeKind::Map)
            return st->fields[i];
        }
      }
    }
    return nullptr;
  }

  struct MapKeyMeta {
    int key_kind;
    int key_sz;
    std::string store_ty;
  };

  MapKeyMeta map_key_meta(const TypePtr& kt,
                          const std::string& actual_kty) const {
    if (kt && kt->kind != TypeKind::Var) {
      switch (kt->kind) {
        case TypeKind::String:
          return {3, 8, "ptr"};
        case TypeKind::U8:
          return {0, 1, "i8"};
        case TypeKind::Bool:
          return {0, 1, "i1"};
        case TypeKind::Int:
        case TypeKind::Enum:
          return {1, 4, "i32"};
        case TypeKind::I64:
        case TypeKind::Usize:
          return {2, 8, "i64"};
        case TypeKind::Ptr:
          return {2, 8, "ptr"};
        default:
          break;
      }
    }
    if (actual_kty == "i8") return {0, 1, "i8"};
    if (actual_kty == "i1") return {0, 1, "i1"};
    if (actual_kty == "i32") return {1, 4, "i32"};
    if (actual_kty == "i64") return {2, 8, "i64"};
    return {3, 8, "ptr"};
  }

  std::string store_map_key_slot(FnGen& cg, const std::string& kval,
                                 const std::string& actual_kty,
                                 const MapKeyMeta& km) {
    std::string v = kval;
    std::string slot_ty = km.store_ty;
    if (km.key_kind == 0) {
      slot_ty = "i8";
      if (actual_kty == "i1") {
        std::string z = cg.fresh();
        cg.lines.push_back("  " + z + " = zext i1 " + v + " to i8");
        v = z;
      } else if (actual_kty == "i32") {
        std::string t = cg.fresh();
        cg.lines.push_back("  " + t + " = trunc i32 " + v + " to i8");
        v = t;
      }
    } else if (km.store_ty == "i64" && actual_kty == "i32") {
      std::string z = cg.fresh();
      cg.lines.push_back("  " + z + " = zext i32 " + v + " to i64");
      v = z;
    }
    std::string slot = "%map.k." + std::to_string(cg.tmp++);
    hoist_alloca(cg, slot, slot_ty);
    cg.lines.push_back("  store " + slot_ty + " " + v + ", ptr " + slot);
    return slot;
  }

  std::string llvm_type_from_ann(const FnGen& cg, const TypeAnn* a) const {
    if (!a) return "";
    if (a->elem) return "%Array";
    if (a->key && a->val) return "ptr";
    if (a->name == "int") return "i32";
    if (a->name == "i64") return "i64";
    if (a->name == "u8") return "i8";
    if (a->name == "usize") return "i64";
    if (a->name == "float") return "double";
    if (a->name == "bool") return "i1";
    if (a->name == "str" || a->name == "ptr") return "ptr";
    if (structs_.count(a->name)) return llvm_struct_ty_name(a->name);
    std::string mp = mod_prefix_of(cg);
    if (!mp.empty() && structs_.count(mp + a->name))
      return llvm_struct_ty_name(mp + a->name);
    if (auto et = find_enum_cg(cg, a->name)) return llvm_type(et);
    return "";
  }

  TypePtr resolve_expr_type(const FnGen& cg, Expr* e) const {
    if (!e) return nullptr;
    if (auto* nm = dynamic_cast<Name*>(e)) {
      auto it = cg.local_types.find(nm->id);
      if (it != cg.local_types.end()) return it->second;
      return nullptr;
    }
    if (auto* fg = dynamic_cast<FieldGet*>(e)) {
      TypePtr bt = resolve_expr_type(cg, fg->base.get());
      if (bt && bt->kind == TypeKind::Struct) {
        auto sit = structs_.find(bt->struct_name);
        if (sit != structs_.end()) {
          for (size_t i = 0; i < sit->second->field_names.size(); ++i) {
            if (sit->second->field_names[i] == fg->field)
              return sit->second->fields[i];
          }
        }
      }
      for (const auto& [sn, st] : structs_) {
        (void)sn;
        for (size_t i = 0; i < st->field_names.size(); ++i) {
          if (st->field_names[i] == fg->field) return st->fields[i];
        }
      }
      return nullptr;
    }
    if (auto* ix = dynamic_cast<Index*>(e)) {
      TypePtr bt = resolve_expr_type(cg, ix->base.get());
      if (bt && bt->kind == TypeKind::Array) return bt->elem;
      if (bt && bt->kind == TypeKind::Map) return bt->val;
      return nullptr;
    }
    return nullptr;
  }

  std::string resolve_array_elem_ty(const FnGen& cg, Expr* arr_expr,
                                    const std::string& arr_val) const {
    if (!arr_val.empty()) {
      auto it = array_elem_ty_.find(arr_val);
      if (it != array_elem_ty_.end() && !it->second.empty()) return it->second;
      auto vit = val_types_.find(arr_val);
      if (vit != val_types_.end() && vit->second &&
          vit->second->kind == TypeKind::Array && vit->second->elem)
        return llvm_type(vit->second->elem);
    }
    if (auto* nm = dynamic_cast<Name*>(arr_expr)) {
      auto it = cg.array_elem.find(nm->id);
      if (it != cg.array_elem.end() && !it->second.empty()) return it->second;
    }
    if (TypePtr et = resolve_expr_type(cg, arr_expr)) {
      if (et->kind == TypeKind::Array && et->elem) return llvm_type(et->elem);
    }
    if (auto* fg = dynamic_cast<FieldGet*>(arr_expr)) {
      for (const auto& [sn, st] : structs_) {
        (void)sn;
        for (size_t i = 0; i < st->field_names.size(); ++i) {
          if (st->field_names[i] == fg->field &&
              st->fields[i]->kind == TypeKind::Array)
            return llvm_type(st->fields[i]->elem);
        }
      }
    }
    return "i32";
  }

  std::string emit_norm_index(FnGen& cg, const std::string& arr,
                              const std::string& idx) {
    std::string len = cg.fresh();
    cg.lines.push_back("  " + len + " = extractvalue %Array " + arr + ", 0");
    std::string norm = cg.fresh();
    cg.lines.push_back("  " + norm + " = call i32 @mylang_norm_index(i32 " +
                       idx + ", i32 " + len + ")");
    return norm;
  }

  std::pair<std::string, std::string> emit_lvalue_ptr(FnGen& cg, Expr* e) {
    if (auto* nm = dynamic_cast<Name*>(e)) {
      auto it = cg.locals.find(nm->id);
      if (it == cg.locals.end())
        throw std::runtime_error("unknown variable '" + nm->id + "'");
      std::string ty = it->second.first;
      std::string slot = ensure_local(cg, nm->id, ty);
      return {ty, slot};
    }
    if (auto* ix = dynamic_cast<Index*>(e)) {
      auto [bty, base] = emit_expr(cg, ix->base.get());
      (void)bty;
      std::string elem_ty = resolve_array_elem_ty(cg, ix->base.get(), base);
      auto [ity, idx] = emit_expr(cg, ix->index.get());
      (void)ity;
      std::string nidx = emit_norm_index(cg, base, idx);
      std::string data = cg.fresh();
      cg.lines.push_back("  " + data + " = extractvalue %Array " + base +
                         ", 2");
      std::string ptr = cg.fresh();
      cg.lines.push_back("  " + ptr + " = getelementptr inbounds " + elem_ty +
                         ", ptr " + data + ", i32 " + nidx);
      return {elem_ty, ptr};
    }
    if (auto* fg = dynamic_cast<FieldGet*>(e)) {
      auto [bty, bptr] = emit_lvalue_ptr(cg, fg->base.get());
      TypePtr sty;
      for (auto& [n, t] : structs_) {
        if (llvm_struct_ty_name(n) == bty) {
          sty = t;
          break;
        }
      }
      if (!sty) throw std::runtime_error("field assign on non-struct");
      size_t fidx = sty->field_names.size();
      for (size_t i = 0; i < sty->field_names.size(); ++i) {
        if (sty->field_names[i] == fg->field) {
          fidx = i;
          break;
        }
      }
      if (fidx == sty->field_names.size())
        throw std::runtime_error("unknown field in codegen");
      std::string fty = llvm_type(sty->fields[fidx]);
      std::string fptr = cg.fresh();
      cg.lines.push_back("  " + fptr + " = getelementptr inbounds " + bty +
                         ", ptr " + bptr + ", i32 0, i32 " +
                         std::to_string(fidx));
      return {fty, fptr};
    }
    throw std::runtime_error("invalid assignment target in codegen");
  }

  void emit_stmt(FnGen& cg, Stmt* s) {
    if (dynamic_cast<Pass*>(s)) return;
    if (cg.dbg_enabled && s->line > 0) {
      std::string sp = emit_cstr_ptr(cg, cg.source_file);
      cg.lines.push_back("  call void @mylang_dbg_step(ptr " + sp + ", i32 " +
                         std::to_string(s->line) + ")");
    }
    if (auto* br = dynamic_cast<Break*>(s)) {
      (void)br;
      if (cg.loops.empty()) throw std::runtime_error("break outside loop");
      cg.lines.push_back("  br label %" + cg.loops.back().brk);
      cg.terminated = true;
      return;
    }
    if (auto* cont = dynamic_cast<Continue*>(s)) {
      (void)cont;
      if (cg.loops.empty()) throw std::runtime_error("continue outside loop");
      cg.lines.push_back("  br label %" + cg.loops.back().cont);
      cg.terminated = true;
      return;
    }
    if (auto* e = dynamic_cast<ExprStmt*>(s)) {
      emit_expr(cg, e->expr.get());
      return;
    }
    if (auto* l = dynamic_cast<Let*>(s)) {
      auto [ty, val] = emit_expr(cg, l->value.get());
      if (l->ann && !l->ann->elem && l->ann->name == "usize" && ty == "i32") {
        std::string z = cg.fresh();
        cg.lines.push_back("  " + z + " = zext i32 " + val + " to i64");
        ty = "i64";
        val = z;
      } else if (l->ann && !l->ann->elem && l->ann->name == "i64" &&
                 ty == "i32") {
        std::string s = cg.fresh();
        cg.lines.push_back("  " + s + " = sext i32 " + val + " to i64");
        ty = "i64";
        val = s;
        val_types_[val] = Type::make(TypeKind::I64);
      } else if (l->ann && !l->ann->elem && l->ann->name == "u8" &&
                 ty == "i32") {
        std::string t = cg.fresh();
        cg.lines.push_back("  " + t + " = trunc i32 " + val + " to i8");
        ty = "i8";
        val = t;
      }
      if (ty == "%Array") {
        std::string ann_et =
            (l->ann && l->ann->elem)
                ? llvm_type_from_ann(cg, l->ann->elem.get())
                : "";
        auto it = array_elem_ty_.find(val);
        if (!ann_et.empty())
          cg.array_elem[l->name] = ann_et;
        else if (it != array_elem_ty_.end() && !it->second.empty())
          cg.array_elem[l->name] = it->second;
        else
          cg.array_elem[l->name] = "";
      }
      if (l->ann) {
        if (auto at = type_from_ann(cg, l->ann.get()))
          cg.local_types[l->name] = at;
      } else if (val_types_.count(val)) {
        cg.local_types[l->name] = val_types_[val];
      }
      if (!cg.loops.empty() && cg.boxed_vars.count(l->name)) {
        int sz = std::max(8, elem_byte_size(ty));
        std::string slot =
            "%loc.box." + std::to_string(cg.tmp++) + "." + l->name;
        cg.lines.push_back("  " + slot + " = call ptr @mylang_alloc(i64 " +
                           std::to_string(sz) + ")");
        cg.locals[l->name] = {ty, slot};
        cg.lines.push_back("  store " + ty + " " + val + ", ptr " + slot);
        return;
      }
      auto slot = ensure_local(cg, l->name, ty);
      cg.lines.push_back("  store " + ty + " " + val + ", ptr " + slot);
      if (cg.dbg_enabled) {
        TypePtr st = cg.local_types.count(l->name) ? cg.local_types[l->name]
                                                   : nullptr;
        if (!st && ty == "ptr" && dynamic_cast<StringLit*>(l->value.get()))
          st = Type::make(TypeKind::String);
        emit_dbg_var(cg, l->name, ty, val, st);
      }
      return;
    }
    if (auto* a = dynamic_cast<Assign*>(s)) {
      auto [ty, val] = emit_expr(cg, a->value.get());
      if (ty == "%Array") {
        auto it = array_elem_ty_.find(val);
        if (it != array_elem_ty_.end()) cg.array_elem[a->name] = it->second;
        else cg.array_elem[a->name] = "i32";
      }
      if (val_types_.count(val)) cg.local_types[a->name] = val_types_[val];
      auto slot = ensure_local(cg, a->name, ty);
      cg.lines.push_back("  store " + ty + " " + val + ", ptr " + slot);
      if (cg.dbg_enabled) {
        TypePtr st = cg.local_types.count(a->name) ? cg.local_types[a->name]
                                                   : nullptr;
        if (!st && ty == "ptr" && dynamic_cast<StringLit*>(a->value.get()))
          st = Type::make(TypeKind::String);
        emit_dbg_var(cg, a->name, ty, val, st);
      }
      return;
    }
    if (auto* a = dynamic_cast<AugAssign*>(s)) {
      auto [ty, cur] = load_var(cg, a->name);
      bool lhs_signed_i64 = is_signed_i64(cur);
      auto [rty, rhs] = emit_expr(cg, a->value.get());
      if (ty == "i8" && rty == "i32") {
        std::string tr = cg.fresh();
        cg.lines.push_back("  " + tr + " = trunc i32 " + rhs + " to i8");
        rhs = tr;
      } else if (ty == "i64" && rty == "i32") {
        std::string z = cg.fresh();
        cg.lines.push_back("  " + z + " = " +
                           (lhs_signed_i64 ? "sext" : "zext") + " i32 " + rhs +
                           " to i64");
        rhs = z;
      } else if (ty == "double" && rty == "i32") {
        std::string fp = cg.fresh();
        cg.lines.push_back("  " + fp + " = sitofp i32 " + rhs + " to double");
        rhs = fp;
      }
      std::string res = cg.fresh();
      std::string op;
      if (ty == "double") {
        if (a->op == "+")
          op = "fadd";
        else if (a->op == "-")
          op = "fsub";
        else if (a->op == "*")
          op = "fmul";
        else
          op = "fdiv";
        cg.lines.push_back("  " + res + " = " + op + " double " + cur + ", " +
                           rhs);
      } else {
        bool is_unsigned = (ty == "i8" || (ty == "i64" && !lhs_signed_i64));
        if (a->op == "+")
          op = "add";
        else if (a->op == "-")
          op = "sub";
        else if (a->op == "*")
          op = "mul";
        else if (a->op == "/")
          op = is_unsigned ? "udiv" : "sdiv";
        else if (a->op == "&")
          op = "and";
        else if (a->op == "|")
          op = "or";
        else if (a->op == "^")
          op = "xor";
        else if (a->op == "<<")
          op = "shl";
        else
          op = is_unsigned ? "lshr" : "ashr";
        cg.lines.push_back("  " + res + " = " + op + " " + ty + " " + cur +
                           ", " + rhs);
      }
      auto slot = ensure_local(cg, a->name, ty);
      cg.lines.push_back("  store " + ty + " " + res + ", ptr " + slot);
      if (cg.dbg_enabled) {
        TypePtr st = cg.local_types.count(a->name) ? cg.local_types[a->name]
                                                   : nullptr;
        emit_dbg_var(cg, a->name, ty, res, st);
      }
      return;
    }
    if (auto* a = dynamic_cast<IndexAssign*>(s)) {
      auto [bty, base] = emit_expr(cg, a->base.get());
      if (bty == "ptr") {
        if (auto mt = resolve_map_type(cg, a->base.get(), base)) {
          auto [kty, kval] = emit_expr(cg, a->index.get());
          auto [vty, vval] = emit_expr(cg, a->value.get());
          if (!mt->key) {
            mt->key = type_from_llvm_ty(kty);
            if (val_types_.count(vval))
              mt->val = val_types_[vval];
            else {
              mt->val = type_from_llvm_ty(vty);
              if (mt->val->kind == TypeKind::Array &&
                  array_elem_ty_.count(vval) && !array_elem_ty_[vval].empty())
                mt->val->elem = type_from_llvm_ty(array_elem_ty_[vval]);
            }
          }
          auto km = map_key_meta(mt->key, kty);
          std::string kslot = store_map_key_slot(cg, kval, kty, km);
          std::string want_vty =
              (mt->val && mt->val->kind != TypeKind::Var) ? llvm_type(mt->val)
                                                          : vty;
          if (want_vty == "i8" && vty == "i32") {
            std::string t = cg.fresh();
            cg.lines.push_back("  " + t + " = trunc i32 " + vval + " to i8");
            vval = t;
          } else if (want_vty == "i64" && vty == "i32") {
            std::string z = cg.fresh();
            cg.lines.push_back("  " + z + " = zext i32 " + vval + " to i64");
            vval = z;
          }
          int vsz = elem_byte_size(want_vty);
          std::string vslot = cg.fresh();
          cg.lines.push_back("  " + vslot +
                             " = call ptr @mylang_map_set_slot(ptr " + base +
                             ", ptr " + kslot + ", i32 " +
                             std::to_string(km.key_kind) + ", i32 " +
                             std::to_string(km.key_sz) + ", i32 " +
                             std::to_string(vsz) + ")");
          cg.lines.push_back("  store " + want_vty + " " + vval + ", ptr " +
                             vslot);
          return;
        }
      }
      std::string elem_ty = resolve_array_elem_ty(cg, a->base.get(), base);
      auto [ity, idx] = emit_expr(cg, a->index.get());
      (void)ity;
      std::string nidx = emit_norm_index(cg, base, idx);
      auto [vty, val] = emit_expr(cg, a->value.get());
      if (elem_ty == "i8" && vty == "i32") {
        std::string t = cg.fresh();
        cg.lines.push_back("  " + t + " = trunc i32 " + val + " to i8");
        val = t;
      } else if (elem_ty == "i64" && vty == "i32") {
        std::string z = cg.fresh();
        cg.lines.push_back("  " + z + " = zext i32 " + val + " to i64");
        val = z;
      }
      std::string data = cg.fresh();
      cg.lines.push_back("  " + data +
                         " = extractvalue %Array " + base + ", 2");
      std::string ptr = cg.fresh();
      cg.lines.push_back("  " + ptr + " = getelementptr inbounds " + elem_ty +
                         ", ptr " + data + ", i32 " + nidx);
      cg.lines.push_back("  store " + elem_ty + " " + val + ", ptr " + ptr);
      return;
    }
    if (auto* a = dynamic_cast<FieldAssign*>(s)) {
      auto [bty, bptr] = emit_lvalue_ptr(cg, a->base.get());
      TypePtr sty;
      for (auto& [n, t] : structs_) {
        if (llvm_struct_ty_name(n) == bty) {
          sty = t;
          break;
        }
      }
      if (!sty) throw std::runtime_error("field assign on non-struct");
      size_t fidx = sty->field_names.size();
      for (size_t i = 0; i < sty->field_names.size(); ++i) {
        if (sty->field_names[i] == a->field) {
          fidx = i;
          break;
        }
      }
      if (fidx == sty->field_names.size())
        throw std::runtime_error("unknown field in codegen");
      auto [vty, val] = emit_expr(cg, a->value.get());
      (void)vty;
      std::string fty = llvm_type(sty->fields[fidx]);
      std::string fptr = cg.fresh();
      cg.lines.push_back("  " + fptr + " = getelementptr inbounds " + bty +
                         ", ptr " + bptr + ", i32 0, i32 " +
                         std::to_string(fidx));
      cg.lines.push_back("  store " + fty + " " + val + ", ptr " + fptr);
      return;
    }
    if (auto* d = dynamic_cast<Defer*>(s)) {
      std::string flag = "%defer.active." + std::to_string(cg.defers.size());
      cg.lines.insert(cg.lines.begin() + 2,
                      {"  " + flag + " = alloca i1",
                       "  store i1 false, ptr " + flag});
      cg.lines.push_back("  store i1 true, ptr " + flag);
      cg.defers.push_back(
          {flag, d->stmt.get(), cg.locals, cg.local_types, cg.array_elem});
      return;
    }
    if (auto* r = dynamic_cast<Return*>(s)) {
      if (!r->value) {
        emit_defers(cg);
        if (cg.dbg_enabled) {
          cg.lines.push_back("  call void @mylang_dbg_leave()");
        }
        cg.lines.push_back("  ret void");
      } else {
        auto [ty, val] = emit_expr(cg, r->value.get());
        emit_defers(cg);
        if (cg.dbg_enabled) {
          cg.lines.push_back("  call void @mylang_dbg_leave()");
        }
        if (ty == "void" || cg.ret_ty == "void")
          cg.lines.push_back("  ret void");
        else
          cg.lines.push_back("  ret " + ty + " " + val);
      }
      cg.terminated = true;
      return;
    }
    if (auto* i = dynamic_cast<If*>(s)) {
      emit_if(cg, i);
      return;
    }
    if (auto* m = dynamic_cast<Match*>(s)) {
      emit_match(cg, m);
      return;
    }
    if (auto* w = dynamic_cast<While*>(s)) {
      emit_while(cg, w);
      return;
    }
    if (auto* f = dynamic_cast<For*>(s)) {
      emit_for(cg, f);
      return;
    }
    throw std::runtime_error("unsupported statement in codegen");
  }

  void emit_if(FnGen& cg, If* stmt) {
    std::string end = cg.label("ifend");
    auto emit_branch = [&](Expr* cond, const std::vector<StmtPtr>& body,
                           const std::string& false_l) {
      auto [cty, cval] = emit_expr(cg, cond);
      (void)cty;
      std::string then_l = cg.label("ifbody");
      cg.lines.push_back("  br i1 " + cval + ", label %" + then_l +
                         ", label %" + false_l);
      cg.lines.push_back(then_l + ":");
      cg.terminated = false;
      for (auto& st : body) {
        if (cg.terminated) break;
        emit_stmt(cg, st.get());
      }
      if (!cg.terminated) cg.lines.push_back("  br label %" + end);
      cg.terminated = false;
    };

    std::vector<std::string> elif_labels;
    for (size_t i = 0; i < stmt->elifs.size(); ++i)
      elif_labels.push_back(cg.label("elifchain"));
    std::string else_l =
        stmt->has_else ? cg.label("else") : end;
    std::string first_false =
        elif_labels.empty() ? else_l : elif_labels[0];

    emit_branch(stmt->cond.get(), stmt->then_body, first_false);
    for (size_t i = 0; i < stmt->elifs.size(); ++i) {
      cg.lines.push_back(elif_labels[i] + ":");
      std::string nxt =
          (i + 1 < stmt->elifs.size()) ? elif_labels[i + 1] : else_l;
      emit_branch(stmt->elifs[i].first.get(), stmt->elifs[i].second, nxt);
    }
    if (stmt->has_else) {
      cg.lines.push_back(else_l + ":");
      cg.terminated = false;
      for (auto& st : stmt->else_body) {
        if (cg.terminated) break;
        emit_stmt(cg, st.get());
      }
      if (!cg.terminated) cg.lines.push_back("  br label %" + end);
    }
    cg.lines.push_back(end + ":");
    cg.terminated = false;
  }

  void emit_match(FnGen& cg, Match* stmt) {
    auto [sty, sval] = emit_expr(cg, stmt->scrutinee.get());
    std::string end_l = cg.label("match.end");
    std::vector<std::string> arm_labels;
    int wild_idx = -1;
    for (size_t i = 0; i < stmt->arms.size(); ++i) {
      arm_labels.push_back(cg.label("match.arm"));
      if (stmt->arms[i].pat.kind == PatternKind::Wildcard && wild_idx < 0)
        wild_idx = static_cast<int>(i);
    }
    std::string default_l = (wild_idx >= 0) ? arm_labels[wild_idx] : end_l;

    // Check if scrutinee is a tagged-union enum
    TypePtr tagged_enum;
    for (const auto& [ename, et] : enums_) {
      if (!is_unit_enum(et) && llvm_struct_ty_name(ename) == sty) {
        tagged_enum = et;
        break;
      }
    }

    std::string scrut_slot;
    if (sty == "ptr") {
      // String match: sequential strcmp chain
      std::vector<size_t> str_arms;
      for (size_t i = 0; i < stmt->arms.size(); ++i) {
        if (wild_idx >= 0 && static_cast<int>(i) >= wild_idx) break;
        if (stmt->arms[i].pat.kind == PatternKind::String)
          str_arms.push_back(i);
      }
      if (str_arms.empty()) {
        cg.lines.push_back("  br label %" + default_l);
      } else {
        for (size_t k = 0; k < str_arms.size(); ++k) {
          size_t ai = str_arms[k];
          std::string next_l = (k + 1 < str_arms.size())
                                   ? cg.label("match.strnext")
                                   : default_l;
          auto [gname, glen] = mangle_string(stmt->arms[ai].pat.str_val);
          (void)glen;
          std::string litp = cg.fresh();
          cg.lines.push_back("  " + litp + " = getelementptr inbounds i8, ptr " +
                             gname + ", i64 0");
          std::string cmp = cg.fresh();
          cg.lines.push_back("  " + cmp + " = call i32 @strcmp(ptr " + sval +
                             ", ptr " + litp + ")");
          std::string eq = cg.fresh();
          cg.lines.push_back("  " + eq + " = icmp eq i32 " + cmp + ", 0");
          cg.lines.push_back("  br i1 " + eq + ", label %" + arm_labels[ai] +
                             ", label %" + next_l);
          if (k + 1 < str_arms.size()) cg.lines.push_back(next_l + ":");
        }
      }
    } else {
      std::string sw_ty = sty;
      std::string sw_val = sval;
      if (tagged_enum) {
        scrut_slot = "%match.scrut." + std::to_string(cg.tmp++);
        hoist_alloca(cg, scrut_slot, sty);
        cg.lines.push_back("  store " + sty + " " + sval + ", ptr " +
                           scrut_slot);
        sw_val = cg.fresh();
        cg.lines.push_back("  " + sw_val + " = extractvalue " + sty + " " +
                           sval + ", 0");
        sw_ty = "i32";
      }
      std::ostringstream sw;
      sw << "  switch " << sw_ty << " " << sw_val << ", label %" << default_l
         << " [";
      std::unordered_set<long long> seen;
      for (size_t i = 0; i < stmt->arms.size(); ++i) {
        if (wild_idx >= 0 && static_cast<int>(i) >= wild_idx) break;
        const auto& pat = stmt->arms[i].pat;
        long long cval = 0;
        if (pat.kind == PatternKind::Variant) {
          auto et = find_enum_cg(cg, pat.enum_name);
          for (size_t v = 0; v < et->variant_names.size(); ++v) {
            if (et->variant_names[v] == pat.variant_name) {
              cval = static_cast<long long>(v);
              break;
            }
          }
        } else if (pat.kind == PatternKind::Int) {
          cval = pat.int_val;
        } else if (pat.kind == PatternKind::Bool) {
          cval = pat.bool_val ? 1 : 0;
        } else {
          continue;
        }
        if (seen.insert(cval).second) {
          sw << " " << sw_ty << " " << cval << ", label %" << arm_labels[i];
        }
      }
      sw << " ]";
      cg.lines.push_back(sw.str());
    }

    for (size_t i = 0; i < stmt->arms.size(); ++i) {
      const auto& arm = stmt->arms[i];
      cg.lines.push_back(arm_labels[i] + ":");
      // Save shadowed bindings only
      std::vector<std::pair<std::string,
                            std::pair<bool, std::pair<std::string, std::string>>>>
          saved_locals;
      std::vector<std::pair<std::string, std::pair<bool, TypePtr>>>
          saved_local_types;
      std::vector<std::pair<std::string, std::pair<bool, std::string>>>
          saved_arr;
      if (tagged_enum && arm.pat.kind == PatternKind::Variant &&
          !arm.pat.bindings.empty()) {
        size_t vidx = 0;
        for (size_t v = 0; v < tagged_enum->variant_names.size(); ++v) {
          if (tagged_enum->variant_names[v] == arm.pat.variant_name) {
            vidx = v;
            break;
          }
        }
        const auto& vfields = tagged_enum->variant_fields[vidx];
        std::string payp = cg.fresh();
        cg.lines.push_back("  " + payp + " = getelementptr inbounds " + sty +
                           ", ptr " + scrut_slot + ", i32 0, i32 1");
        std::string pty = variant_payload_struct_ty(vfields);
        for (size_t j = 0; j < arm.pat.bindings.size(); ++j) {
          const std::string& bname = arm.pat.bindings[j];
          if (bname == "_") continue;
          auto lit = cg.locals.find(bname);
          if (lit != cg.locals.end())
            saved_locals.push_back({bname, {true, lit->second}});
          else
            saved_locals.push_back({bname, {false, {}}});
          auto ltit = cg.local_types.find(bname);
          if (ltit != cg.local_types.end())
            saved_local_types.push_back({bname, {true, ltit->second}});
          else
            saved_local_types.push_back({bname, {false, nullptr}});
          auto ait = cg.array_elem.find(bname);
          if (ait != cg.array_elem.end())
            saved_arr.push_back({bname, {true, ait->second}});
          else
            saved_arr.push_back({bname, {false, {}}});

          std::string fty = llvm_type(vfields[j]);
          std::string fp = cg.fresh();
          cg.lines.push_back("  " + fp + " = getelementptr inbounds " + pty +
                             ", ptr " + payp + ", i32 0, i32 " +
                             std::to_string(j));
          std::string fv = cg.fresh();
          cg.lines.push_back("  " + fv + " = load " + fty + ", ptr " + fp);
          std::string bslot =
              "%loc.m" + std::to_string(cg.tmp++) + "." + bname;
          hoist_alloca(cg, bslot, fty);
          cg.lines.push_back("  store " + fty + " " + fv + ", ptr " + bslot);
          cg.locals[bname] = {fty, bslot};
          cg.local_types[bname] = vfields[j];
          if (vfields[j]->kind == TypeKind::Array)
            cg.array_elem[bname] = llvm_type(vfields[j]->elem);
        }
      }

      cg.terminated = false;
      for (auto& st : arm.body) {
        if (cg.terminated) break;
        emit_stmt(cg, st.get());
      }
      if (!cg.terminated) cg.lines.push_back("  br label %" + end_l);

      for (const auto& [bname, prev] : saved_locals) {
        if (prev.first)
          cg.locals[bname] = prev.second;
        else
          cg.locals.erase(bname);
      }
      for (const auto& [bname, prev] : saved_local_types) {
        if (prev.first)
          cg.local_types[bname] = prev.second;
        else
          cg.local_types.erase(bname);
      }
      for (const auto& [bname, prev] : saved_arr) {
        if (prev.first)
          cg.array_elem[bname] = prev.second;
        else
          cg.array_elem.erase(bname);
      }
    }
    cg.lines.push_back(end_l + ":");
    cg.terminated = false;
  }

  void emit_while(FnGen& cg, While* stmt) {
    std::string head = cg.label("whilehead");
    std::string body = cg.label("whilebody");
    std::string end = cg.label("whileend");
    cg.lines.push_back("  br label %" + head);
    cg.lines.push_back(head + ":");
    auto [cty, cval] = emit_expr(cg, stmt->cond.get());
    (void)cty;
    cg.lines.push_back("  br i1 " + cval + ", label %" + body + ", label %" +
                       end);
    cg.lines.push_back(body + ":");
    cg.loops.push_back({head, end});
    cg.terminated = false;
    for (auto& st : stmt->body) {
      if (cg.terminated) break;
      emit_stmt(cg, st.get());
    }
    if (!cg.terminated) cg.lines.push_back("  br label %" + head);
    cg.loops.pop_back();
    cg.lines.push_back(end + ":");
    cg.terminated = false;
  }

  void emit_for(FnGen& cg, For* stmt) {
    if (auto* range = dynamic_cast<Range*>(stmt->iterable.get())) {
      auto [sty, start] = emit_expr(cg, range->start.get());
      auto [ety, endv] = emit_expr(cg, range->end_excl.get());
      (void)sty;
      (void)ety;
      auto slot = ensure_local(cg, stmt->var, "i32");
      cg.lines.push_back("  store i32 " + start + ", ptr " + slot);

      std::string head = cg.label("forhead");
      std::string body = cg.label("forbody");
      std::string step = cg.label("forstep");
      std::string end = cg.label("forend");
      cg.lines.push_back("  br label %" + head);
      cg.lines.push_back(head + ":");
      std::string cur = cg.fresh();
      cg.lines.push_back("  " + cur + " = load i32, ptr " + slot);
      std::string cmp = cg.fresh();
      cg.lines.push_back("  " + cmp + " = icmp slt i32 " + cur + ", " + endv);
      cg.lines.push_back("  br i1 " + cmp + ", label %" + body + ", label %" +
                         end);
      cg.lines.push_back(body + ":");
      cg.loops.push_back({step, end});
      cg.terminated = false;
      for (auto& st : stmt->body) {
        if (cg.terminated) break;
        emit_stmt(cg, st.get());
      }
      if (!cg.terminated) cg.lines.push_back("  br label %" + step);
      cg.lines.push_back(step + ":");
      std::string cur2 = cg.fresh();
      cg.lines.push_back("  " + cur2 + " = load i32, ptr " + slot);
      std::string nxt = cg.fresh();
      cg.lines.push_back("  " + nxt + " = add i32 " + cur2 + ", 1");
      cg.lines.push_back("  store i32 " + nxt + ", ptr " + slot);
      cg.lines.push_back("  br label %" + head);
      cg.loops.pop_back();
      cg.lines.push_back(end + ":");
      cg.terminated = false;
      return;
    }

    // for x in array (or dict keys)
    std::string elem_ty = "i32";
    if (auto* nm = dynamic_cast<Name*>(stmt->iterable.get())) {
      if (cg.array_elem.count(nm->id)) elem_ty = cg.array_elem[nm->id];
    }
    auto [aty, arr] = emit_expr(cg, stmt->iterable.get());
    if (aty == "ptr") {
      if (auto mt = resolve_map_type(cg, stmt->iterable.get(), arr)) {
        elem_ty =
            (mt->key && mt->key->kind != TypeKind::Var) ? llvm_type(mt->key)
                                                        : "ptr";
        std::string kslot = "%fork.arr." + std::to_string(cg.tmp++);
        hoist_alloca(cg, kslot, "%Array");
        cg.lines.push_back("  call void @mylang_map_keys(ptr " + arr +
                           ", ptr " + kslot + ")");
        arr = cg.fresh();
        cg.lines.push_back("  " + arr + " = load %Array, ptr " + kslot);
        array_elem_ty_[arr] = elem_ty;
      }
    }
    if (array_elem_ty_.count(arr) && !array_elem_ty_[arr].empty())
      elem_ty = array_elem_ty_[arr];
    cg.array_elem[stmt->var] = elem_ty;

    std::string len = cg.fresh();
    cg.lines.push_back("  " + len + " = extractvalue %Array " + arr + ", 0");
    std::string data = cg.fresh();
    cg.lines.push_back("  " + data + " = extractvalue %Array " + arr + ", 2");

    auto idx_slot = ensure_local(cg, stmt->var + ".__i", "i32");
    cg.lines.push_back("  store i32 0, ptr " + idx_slot);
    auto var_slot = ensure_local(cg, stmt->var, elem_ty);

    std::string head = cg.label("forarr.head");
    std::string body = cg.label("forarr.body");
    std::string step = cg.label("forarr.step");
    std::string end = cg.label("forarr.end");
    cg.lines.push_back("  br label %" + head);
    cg.lines.push_back(head + ":");
    std::string cur = cg.fresh();
    cg.lines.push_back("  " + cur + " = load i32, ptr " + idx_slot);
    std::string cmp = cg.fresh();
    cg.lines.push_back("  " + cmp + " = icmp slt i32 " + cur + ", " + len);
    cg.lines.push_back("  br i1 " + cmp + ", label %" + body + ", label %" +
                       end);
    cg.lines.push_back(body + ":");
    std::string ptr = cg.fresh();
    cg.lines.push_back("  " + ptr + " = getelementptr inbounds " + elem_ty +
                       ", ptr " + data + ", i32 " + cur);
    std::string val = cg.fresh();
    cg.lines.push_back("  " + val + " = load " + elem_ty + ", ptr " + ptr);
    cg.lines.push_back("  store " + elem_ty + " " + val + ", ptr " + var_slot);
    cg.loops.push_back({step, end});
    cg.terminated = false;
    for (auto& st : stmt->body) {
      if (cg.terminated) break;
      emit_stmt(cg, st.get());
    }
    if (!cg.terminated) cg.lines.push_back("  br label %" + step);
    cg.lines.push_back(step + ":");
    std::string cur2 = cg.fresh();
    cg.lines.push_back("  " + cur2 + " = load i32, ptr " + idx_slot);
    std::string nxt = cg.fresh();
    cg.lines.push_back("  " + nxt + " = add i32 " + cur2 + ", 1");
    cg.lines.push_back("  store i32 " + nxt + ", ptr " + idx_slot);
    cg.lines.push_back("  br label %" + head);
    cg.loops.pop_back();
    cg.lines.push_back(end + ":");
    cg.terminated = false;
  }

  std::pair<std::string, std::string> emit_expr(FnGen& cg, Expr* e) {
    if (auto* n = dynamic_cast<IntLit*>(e))
      return {"i32", std::to_string(n->value)};
    if (auto* n = dynamic_cast<FloatLit*>(e)) {
      std::ostringstream os;
      os.precision(17);
      os << std::fixed << n->value;
      std::string v = os.str();
      if (v.find('.') == std::string::npos) v += ".0";
      return {"double", v};
    }
    if (auto* n = dynamic_cast<BoolLit*>(e))
      return {"i1", n->value ? "1" : "0"};
    if (auto* n = dynamic_cast<StringLit*>(e)) {
      auto [gname, len] = mangle_string(n->value);
      (void)len;
      std::string p = cg.fresh();
      cg.lines.push_back("  " + p + " = getelementptr inbounds i8, ptr " +
                         gname + ", i64 0");
      return {"ptr", p};
    }
    if (auto* n = dynamic_cast<Name*>(e)) {
      if (cg.locals.count(n->id)) return load_var(cg, n->id);
      if (consts_.count(n->id)) return emit_const_ref(cg, n->id);
      std::string mp = mod_prefix_of(cg);
      if (!mp.empty()) {
        std::string qname = mp + n->id;
        if (consts_.count(qname)) return emit_const_ref(cg, qname);
      }
      if (sigs_.count(n->id)) return emit_top_fn_closure(cg, n->id);
      if (!mp.empty() && sigs_.count(mp + n->id))
        return emit_top_fn_closure(cg, mp + n->id);
      return load_var(cg, n->id);
    }
    if (auto* lam = dynamic_cast<Lambda*>(e)) return emit_lambda(cg, lam);
    if (auto* tr = dynamic_cast<TryExpr*>(e)) return emit_try(cg, tr);
    if (auto* u = dynamic_cast<UnaryOp*>(e)) {
      if (u->op == "not") {
        auto [ty, v] = emit_expr(cg, u->operand.get());
        (void)ty;
        std::string r = cg.fresh();
        cg.lines.push_back("  " + r + " = xor i1 " + v + ", 1");
        return {"i1", r};
      }
      if (u->op == "~") {
        auto [ty, v] = emit_expr(cg, u->operand.get());
        std::string r = cg.fresh();
        cg.lines.push_back("  " + r + " = xor " + ty + " " + v + ", -1");
        if (is_signed_i64(v)) val_types_[r] = Type::make(TypeKind::I64);
        return {ty, r};
      }
      if (u->op == "-") {
        auto [ty, v] = emit_expr(cg, u->operand.get());
        std::string r = cg.fresh();
        if (ty == "double")
          cg.lines.push_back("  " + r + " = fneg double " + v);
        else if (ty == "i64") {
          cg.lines.push_back("  " + r + " = sub i64 0, " + v);
          val_types_[r] = Type::make(TypeKind::I64);
        } else
          cg.lines.push_back("  " + r + " = sub i32 0, " + v);
        return {ty, r};
      }
    }
    if (auto* b = dynamic_cast<BinOp*>(e)) return emit_binop(cg, b);
    if (auto* c = dynamic_cast<Call*>(e)) return emit_call(cg, c);
    if (auto* fg = dynamic_cast<FieldGet*>(e)) {
      if (auto* nm = dynamic_cast<Name*>(fg->base.get())) {
        std::string qname = nm->id + "." + fg->field;
        if (consts_.count(qname)) return emit_const_ref(cg, qname);
        if (!cg.locals.count(nm->id) && sigs_.count(qname))
          return emit_top_fn_closure(cg, qname);
      }
      if (auto [et, vidx] = resolve_enum_variant_cg(cg, fg); et) {
        std::vector<ExprPtr> no_args;
        return emit_enum_construct(cg, et, vidx, no_args);
      }
      auto [bty, base] = emit_expr(cg, fg->base.get());
      TypePtr sty;
      for (auto& [n, t] : structs_) {
        if (llvm_struct_ty_name(n) == bty) {
          sty = t;
          break;
        }
      }
      if (!sty) throw std::runtime_error("field get on non-struct");
      size_t fidx = sty->field_names.size();
      for (size_t i = 0; i < sty->field_names.size(); ++i) {
        if (sty->field_names[i] == fg->field) {
          fidx = i;
          break;
        }
      }
      if (fidx == sty->field_names.size())
        throw std::runtime_error("unknown field in codegen");
      std::string fty = llvm_type(sty->fields[fidx]);
      std::string v = cg.fresh();
      cg.lines.push_back("  " + v + " = extractvalue " + bty + " " + base +
                         ", " + std::to_string(fidx));
      if (sty->fields[fidx]->kind == TypeKind::Array)
        array_elem_ty_[v] = llvm_type(sty->fields[fidx]->elem);
      if (sty->fields[fidx]->kind == TypeKind::Map ||
          sty->fields[fidx]->kind == TypeKind::I64 ||
          sty->fields[fidx]->kind == TypeKind::Enum ||
          sty->fields[fidx]->kind == TypeKind::Func)
        val_types_[v] = sty->fields[fidx];
      return {fty, v};
    }
    if (auto* ix = dynamic_cast<Index*>(e)) {
      auto [bty, base] = emit_expr(cg, ix->base.get());
      auto [ity, idx] = emit_expr(cg, ix->index.get());
      if (bty == "ptr") {
        if (auto mt = resolve_map_type(cg, ix->base.get(), base)) {
          auto km = map_key_meta(mt->key, ity);
          std::string kslot = store_map_key_slot(cg, idx, ity, km);
          std::string vty =
              (mt->val && mt->val->kind != TypeKind::Var) ? llvm_type(mt->val)
                                                          : "i32";
          std::string vslot = cg.fresh();
          cg.lines.push_back("  " + vslot +
                             " = call ptr @mylang_map_get_slot_checked(ptr " +
                             base + ", ptr " + kslot + ")");
          std::string v = cg.fresh();
          cg.lines.push_back("  " + v + " = load " + vty + ", ptr " + vslot);
          if (mt->val && mt->val->kind == TypeKind::Array)
            array_elem_ty_[v] = llvm_type(mt->val->elem);
          if (mt->val && (mt->val->kind == TypeKind::Map ||
                          mt->val->kind == TypeKind::Func ||
                          mt->val->kind == TypeKind::I64 ||
                          mt->val->kind == TypeKind::Enum))
            val_types_[v] = mt->val;
          return {vty, v};
        }
        std::string b = cg.fresh();
        cg.lines.push_back("  " + b + " = call i8 @mylang_str_byte_at(ptr " +
                           base + ", i32 " + idx + ")");
        return {"i8", b};
      }
      std::string elem_ty = resolve_array_elem_ty(cg, ix->base.get(), base);
      std::string nidx = emit_norm_index(cg, base, idx);
      std::string data = cg.fresh();
      cg.lines.push_back("  " + data +
                         " = extractvalue %Array " + base + ", 2");
      std::string ptr = cg.fresh();
      cg.lines.push_back("  " + ptr + " = getelementptr inbounds " + elem_ty +
                         ", ptr " + data + ", i32 " + nidx);
      std::string v = cg.fresh();
      cg.lines.push_back("  " + v + " = load " + elem_ty + ", ptr " + ptr);
      {
        TypePtr arr_t;
        if (val_types_.count(base) && val_types_[base] &&
            val_types_[base]->kind == TypeKind::Array)
          arr_t = val_types_[base];
        else
          arr_t = resolve_expr_type(cg, ix->base.get());
        if (arr_t && arr_t->kind == TypeKind::Array && arr_t->elem) {
          val_types_[v] = arr_t->elem;
          if (arr_t->elem->kind == TypeKind::Array && arr_t->elem->elem)
            array_elem_ty_[v] = llvm_type(arr_t->elem->elem);
        }
      }
      return {elem_ty, v};
    }
    if (auto* sl = dynamic_cast<Slice*>(e)) {
      auto [bty, base] = emit_expr(cg, sl->base.get());
      std::string lo = "0", hi = "0";
      int has_lo = 0, has_hi = 0;
      if (sl->start) {
        auto [lty, lv] = emit_expr(cg, sl->start.get());
        (void)lty;
        lo = lv;
        has_lo = 1;
      }
      if (sl->end_excl) {
        auto [hty, hv] = emit_expr(cg, sl->end_excl.get());
        (void)hty;
        hi = hv;
        has_hi = 1;
      }
      if (bty == "ptr") {
        std::string r = cg.fresh();
        cg.lines.push_back("  " + r + " = call ptr @mylang_str_slice(ptr " +
                           base + ", i32 " + lo + ", i32 " +
                           std::to_string(has_lo) + ", i32 " + hi + ", i32 " +
                           std::to_string(has_hi) + ")");
        return {"ptr", r};
      }
      std::string elem_ty = resolve_array_elem_ty(cg, sl->base.get(), base);
      int esz = elem_byte_size(elem_ty);
      std::string src_slot = "%arr.src." + std::to_string(cg.tmp++);
      std::string out_slot = "%arr.out." + std::to_string(cg.tmp++);
      hoist_alloca(cg, src_slot, "%Array");
      hoist_alloca(cg, out_slot, "%Array");
      cg.lines.push_back("  store %Array " + base + ", ptr " + src_slot);
      cg.lines.push_back("  call void @mylang_arr_slice(ptr " + src_slot +
                         ", i32 " + lo + ", i32 " + std::to_string(has_lo) +
                         ", i32 " + hi + ", i32 " + std::to_string(has_hi) +
                         ", i32 " + std::to_string(esz) + ", ptr " + out_slot +
                         ")");
      std::string res = cg.fresh();
      cg.lines.push_back("  " + res + " = load %Array, ptr " + out_slot);
      array_elem_ty_[res] = elem_ty;
      return {"%Array", res};
    }
    if (auto* a = dynamic_cast<ArrayLit*>(e)) return emit_array(cg, a);
    if (auto* d = dynamic_cast<DictLit*>(e)) return emit_dict(cg, d);
    throw std::runtime_error("unsupported expression in codegen");
  }

  std::unordered_map<std::string, std::string> array_elem_ty_;
  std::unordered_map<std::string, TypePtr> val_types_;

  std::pair<std::string, std::string> emit_dict(FnGen& cg, DictLit* d) {
    if (d->entries.empty()) {
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r +
                         " = call ptr @mylang_map_new(i32 0, i32 0, i32 0)");
      val_types_[r] = Type::make(TypeKind::Map);
      return {"ptr", r};
    }
    std::vector<std::pair<std::pair<std::string, std::string>,
                          std::pair<std::string, std::string>>>
        evals;
    for (auto& [ek, ev] : d->entries) {
      auto kv = emit_expr(cg, ek.get());
      auto vv = emit_expr(cg, ev.get());
      evals.push_back({kv, vv});
    }
    std::string kty = evals[0].first.first;
    std::string vty = evals[0].second.first;
    TypePtr kt = type_from_llvm_ty(kty);
    TypePtr vt;
    if (val_types_.count(evals[0].second.second))
      vt = val_types_[evals[0].second.second];
    else {
      vt = type_from_llvm_ty(vty);
      if (vt->kind == TypeKind::Array &&
          array_elem_ty_.count(evals[0].second.second) &&
          !array_elem_ty_[evals[0].second.second].empty())
        vt->elem = type_from_llvm_ty(array_elem_ty_[evals[0].second.second]);
    }
    auto km = map_key_meta(kt, kty);
    int vsz = elem_byte_size(vty);
    std::string m = cg.fresh();
    cg.lines.push_back("  " + m + " = call ptr @mylang_map_new(i32 " +
                       std::to_string(km.key_kind) + ", i32 " +
                       std::to_string(km.key_sz) + ", i32 " +
                       std::to_string(vsz) + ")");
    for (const auto& [kv, vv] : evals) {
      std::string kslot = store_map_key_slot(cg, kv.second, kv.first, km);
      std::string vslot = cg.fresh();
      cg.lines.push_back("  " + vslot +
                         " = call ptr @mylang_map_set_slot(ptr " + m +
                         ", ptr " + kslot + ", i32 " +
                         std::to_string(km.key_kind) + ", i32 " +
                         std::to_string(km.key_sz) + ", i32 " +
                         std::to_string(vsz) + ")");
      cg.lines.push_back("  store " + vty + " " + vv.second + ", ptr " + vslot);
    }
    auto mt = Type::make(TypeKind::Map);
    mt->key = kt;
    mt->val = vt;
    val_types_[m] = mt;
    return {"ptr", m};
  }

  void emit_bounds_check(FnGen& cg, const std::string& arr, const std::string& idx) {
    std::string len = cg.fresh();
    cg.lines.push_back("  " + len + " = extractvalue %Array " + arr + ", 0");
    std::string ge0 = cg.fresh();
    cg.lines.push_back("  " + ge0 + " = icmp sge i32 " + idx + ", 0");
    std::string lt = cg.fresh();
    cg.lines.push_back("  " + lt + " = icmp slt i32 " + idx + ", " + len);
    std::string ok = cg.fresh();
    cg.lines.push_back("  " + ok + " = and i1 " + ge0 + ", " + lt);
    std::string bad = cg.label("bounds.bad");
    std::string good = cg.label("bounds.ok");
    cg.lines.push_back("  br i1 " + ok + ", label %" + good + ", label %" + bad);
    cg.lines.push_back(bad + ":");
    std::string msg = cg.fresh();
    cg.lines.push_back("  " + msg +
                       " = getelementptr inbounds i8, ptr @.msg.bounds, i64 0");
    std::string fmt = cg.fresh();
    cg.lines.push_back("  " + fmt +
                       " = getelementptr inbounds i8, ptr @.fmt.str, i64 0");
    std::string ignore = cg.fresh();
    cg.lines.push_back("  " + ignore + " = call i32 (ptr, ...) @printf(ptr " +
                       fmt + ", ptr " + msg + ")");
    cg.lines.push_back("  call void @exit(i32 1)");
    cg.lines.push_back("  unreachable");
    cg.lines.push_back(good + ":");
  }

  std::pair<std::string, std::string> emit_array(FnGen& cg, ArrayLit* a) {
    std::string elem_ty;
    std::vector<std::pair<std::string, std::string>> vals;
    for (auto& el : a->elems) {
      auto v = emit_expr(cg, el.get());
      vals.push_back(v);
      elem_ty = v.first;
    }
    int n = (int)vals.size();
    std::string mem = "null";
    if (n > 0) {
      std::string bytes = cg.fresh();
      int esz = elem_byte_size(elem_ty);
      cg.lines.push_back("  " + bytes + " = mul i64 " + std::to_string(n) +
                         ", " + std::to_string(esz));
      mem = cg.fresh();
      cg.lines.push_back("  " + mem + " = call ptr @mylang_alloc(i64 " + bytes + ")");
      for (int i = 0; i < n; ++i) {
        std::string p = cg.fresh();
        cg.lines.push_back("  " + p + " = getelementptr inbounds " + elem_ty +
                           ", ptr " + mem + ", i32 " + std::to_string(i));
        cg.lines.push_back("  store " + elem_ty + " " + vals[i].second +
                           ", ptr " + p);
      }
    }
    std::string arr0 = cg.fresh();
    cg.lines.push_back("  " + arr0 + " = insertvalue %Array undef, i32 " +
                       std::to_string(n) + ", 0");
    std::string arr1 = cg.fresh();
    cg.lines.push_back("  " + arr1 + " = insertvalue %Array " + arr0 +
                       ", i32 " + std::to_string(n) + ", 1");
    std::string arr2 = cg.fresh();
    cg.lines.push_back("  " + arr2 + " = insertvalue %Array " + arr1 +
                       ", ptr " + mem + ", 2");
    if (!elem_ty.empty()) array_elem_ty_[arr2] = elem_ty;
    if (elem_ty == "%Closure" && !vals.empty() &&
        val_types_.count(vals[0].second) && val_types_[vals[0].second]) {
      auto arr_t = Type::make(TypeKind::Array);
      arr_t->elem = val_types_[vals[0].second];
      val_types_[arr2] = arr_t;
    }
    return {"%Array", arr2};
  }

  std::pair<std::string, std::string> emit_binop(FnGen& cg, BinOp* b) {
    if (b->op == "and" || b->op == "or") {
      // short-circuit
      auto [lty, lv] = emit_expr(cg, b->left.get());
      (void)lty;
      std::string rhs_l = cg.label("sc.rhs");
      std::string end_l = cg.label("sc.end");
      std::string res = "%sc" + std::to_string(cg.tmp++);
      // allocate result
      std::string slot = cg.fresh("scslot");
      cg.lines.push_back("  " + slot + " = alloca i1");
      if (b->op == "and") {
        cg.lines.push_back("  store i1 " + lv + ", ptr " + slot);
        cg.lines.push_back("  br i1 " + lv + ", label %" + rhs_l + ", label %" +
                           end_l);
      } else {
        cg.lines.push_back("  store i1 " + lv + ", ptr " + slot);
        cg.lines.push_back("  br i1 " + lv + ", label %" + end_l + ", label %" +
                           rhs_l);
      }
      cg.lines.push_back(rhs_l + ":");
      auto [rty, rv] = emit_expr(cg, b->right.get());
      (void)rty;
      cg.lines.push_back("  store i1 " + rv + ", ptr " + slot);
      cg.lines.push_back("  br label %" + end_l);
      cg.lines.push_back(end_l + ":");
      std::string out = cg.fresh();
      cg.lines.push_back("  " + out + " = load i1, ptr " + slot);
      (void)res;
      return {"i1", out};
    }

    if (b->op == "in" || b->op == "not in") {
      auto [lty, lv] = emit_expr(cg, b->left.get());
      auto [rty, rv] = emit_expr(cg, b->right.get());
      (void)rty;
      std::string res_i32;
      if (auto mt = resolve_map_type(cg, b->right.get(), rv)) {
        auto km = map_key_meta(mt->key, lty);
        std::string kslot = store_map_key_slot(cg, lv, lty, km);
        res_i32 = cg.fresh();
        cg.lines.push_back("  " + res_i32 + " = call i32 @mylang_map_has(ptr " +
                           rv + ", ptr " + kslot + ")");
      } else {
        res_i32 = cg.fresh();
        cg.lines.push_back("  " + res_i32 +
                           " = call i32 @mylang_str_contains(ptr " + rv +
                           ", ptr " + lv + ")");
      }
      std::string out = cg.fresh();
      cg.lines.push_back("  " + out + " = icmp " +
                         std::string(b->op == "in" ? "ne" : "eq") + " i32 " +
                         res_i32 + ", 0");
      return {"i1", out};
    }

    auto [lty, lv] = emit_expr(cg, b->left.get());
    auto [rty, rv] = emit_expr(cg, b->right.get());

    if ((b->op == "==" || b->op == "!=") && lty == "ptr" && rty == "ptr") {
      std::string cmp = cg.fresh();
      cg.lines.push_back("  " + cmp + " = call i32 @strcmp(ptr " + lv +
                         ", ptr " + rv + ")");
      std::string r = cg.fresh();
      if (b->op == "==")
        cg.lines.push_back("  " + r + " = icmp eq i32 " + cmp + ", 0");
      else
        cg.lines.push_back("  " + r + " = icmp ne i32 " + cmp + ", 0");
      return {"i1", r};
    }

    if (b->op == "+" && lty == "%Array" && rty == "%Array") {
      std::string elem_ty;
      if (array_elem_ty_.count(lv) && !array_elem_ty_[lv].empty())
        elem_ty = array_elem_ty_[lv];
      else if (array_elem_ty_.count(rv) && !array_elem_ty_[rv].empty())
        elem_ty = array_elem_ty_[rv];
      else
        elem_ty = resolve_array_elem_ty(cg, b->left.get(), lv);
      int esz = elem_byte_size(elem_ty);
      std::string a_slot = "%arr.lhs." + std::to_string(cg.tmp++);
      std::string b_slot = "%arr.rhs." + std::to_string(cg.tmp++);
      std::string o_slot = "%arr.cat." + std::to_string(cg.tmp++);
      hoist_alloca(cg, a_slot, "%Array");
      hoist_alloca(cg, b_slot, "%Array");
      hoist_alloca(cg, o_slot, "%Array");
      cg.lines.push_back("  store %Array " + lv + ", ptr " + a_slot);
      cg.lines.push_back("  store %Array " + rv + ", ptr " + b_slot);
      cg.lines.push_back("  call void @mylang_arr_concat(ptr " + a_slot +
                         ", ptr " + b_slot + ", i32 " + std::to_string(esz) +
                         ", ptr " + o_slot + ")");
      std::string res = cg.fresh();
      cg.lines.push_back("  " + res + " = load %Array, ptr " + o_slot);
      array_elem_ty_[res] = elem_ty;
      return {"%Array", res};
    }

    if (b->op == "+" && lty == "ptr" && rty == "ptr") {
      // string concat via malloc + memcpy
      std::string ln = cg.fresh(), rn = cg.fresh();
      cg.lines.push_back("  " + ln + " = call i64 @strlen(ptr " + lv + ")");
      cg.lines.push_back("  " + rn + " = call i64 @strlen(ptr " + rv + ")");
      std::string total = cg.fresh();
      cg.lines.push_back("  " + total + " = add i64 " + ln + ", " + rn);
      std::string total1 = cg.fresh();
      cg.lines.push_back("  " + total1 + " = add i64 " + total + ", 1");
      std::string dst = cg.fresh();
      cg.lines.push_back("  " + dst + " = call ptr @mylang_alloc(i64 " + total1 + ")");
      cg.lines.push_back("  call ptr @memcpy(ptr " + dst + ", ptr " + lv +
                         ", i64 " + ln + ")");
      std::string mid = cg.fresh();
      cg.lines.push_back("  " + mid + " = getelementptr inbounds i8, ptr " +
                         dst + ", i64 " + ln);
      cg.lines.push_back("  call ptr @memcpy(ptr " + mid + ", ptr " + rv +
                         ", i64 " + rn + ")");
      std::string endp = cg.fresh();
      cg.lines.push_back("  " + endp + " = getelementptr inbounds i8, ptr " +
                         mid + ", i64 " + rn);
      cg.lines.push_back("  store i8 0, ptr " + endp);
      return {"ptr", dst};
    }

    if (lty == "i32" && rty == "double") {
      std::string c = cg.fresh();
      cg.lines.push_back("  " + c + " = sitofp i32 " + lv + " to double");
      lv = c;
      lty = "double";
    }
    if (lty == "double" && rty == "i32") {
      std::string c = cg.fresh();
      cg.lines.push_back("  " + c + " = sitofp i32 " + rv + " to double");
      rv = c;
      rty = "double";
    }

    bool signed_64 = is_signed_i64(lv) || is_signed_i64(rv);
    if (lty == "i32" && rty == "i64") {
      std::string z = cg.fresh();
      cg.lines.push_back("  " + z + " = " + (signed_64 ? "sext" : "zext") +
                         " i32 " + lv + " to i64");
      lv = z;
      lty = "i64";
    }
    if (lty == "i64" && rty == "i32") {
      std::string z = cg.fresh();
      cg.lines.push_back("  " + z + " = " + (signed_64 ? "sext" : "zext") +
                         " i32 " + rv + " to i64");
      rv = z;
      rty = "i64";
    }

    if (lty == "i32" && rty == "i8") {
      std::string t = cg.fresh();
      cg.lines.push_back("  " + t + " = trunc i32 " + lv + " to i8");
      lv = t;
      lty = "i8";
    }
    if (lty == "i8" && rty == "i32") {
      std::string t = cg.fresh();
      cg.lines.push_back("  " + t + " = trunc i32 " + rv + " to i8");
      rv = t;
      rty = "i8";
    }

    std::string r = cg.fresh();
    if (lty == "i8") {
      if (b->op == "+") {
        cg.lines.push_back("  " + r + " = add i8 " + lv + ", " + rv);
        return {"i8", r};
      }
      if (b->op == "-") {
        cg.lines.push_back("  " + r + " = sub i8 " + lv + ", " + rv);
        return {"i8", r};
      }
      if (b->op == "*") {
        cg.lines.push_back("  " + r + " = mul i8 " + lv + ", " + rv);
        return {"i8", r};
      }
      if (b->op == "/") {
        cg.lines.push_back("  " + r + " = udiv i8 " + lv + ", " + rv);
        return {"i8", r};
      }
      if (b->op == "%") {
        cg.lines.push_back("  " + r + " = urem i8 " + lv + ", " + rv);
        return {"i8", r};
      }
      if (b->op == "&") {
        cg.lines.push_back("  " + r + " = and i8 " + lv + ", " + rv);
        return {"i8", r};
      }
      if (b->op == "|") {
        cg.lines.push_back("  " + r + " = or i8 " + lv + ", " + rv);
        return {"i8", r};
      }
      if (b->op == "^") {
        cg.lines.push_back("  " + r + " = xor i8 " + lv + ", " + rv);
        return {"i8", r};
      }
      if (b->op == "<<") {
        cg.lines.push_back("  " + r + " = shl i8 " + lv + ", " + rv);
        return {"i8", r};
      }
      if (b->op == ">>") {
        cg.lines.push_back("  " + r + " = lshr i8 " + lv + ", " + rv);
        return {"i8", r};
      }
      const char* pred = "eq";
      if (b->op == "==")
        pred = "eq";
      else if (b->op == "!=")
        pred = "ne";
      else if (b->op == "<")
        pred = "ult";
      else if (b->op == ">")
        pred = "ugt";
      else if (b->op == "<=")
        pred = "ule";
      else
        pred = "uge";
      cg.lines.push_back("  " + r + " = icmp " + pred + " i8 " + lv + ", " +
                         rv);
      return {"i1", r};
    }
    if (lty == "i64") {
      auto ret64 = [&](const std::string& reg) -> std::pair<std::string, std::string> {
        if (signed_64) val_types_[reg] = Type::make(TypeKind::I64);
        return {"i64", reg};
      };
      if (b->op == "+") {
        cg.lines.push_back("  " + r + " = add i64 " + lv + ", " + rv);
        return ret64(r);
      }
      if (b->op == "-") {
        cg.lines.push_back("  " + r + " = sub i64 " + lv + ", " + rv);
        return ret64(r);
      }
      if (b->op == "*") {
        cg.lines.push_back("  " + r + " = mul i64 " + lv + ", " + rv);
        return ret64(r);
      }
      if (b->op == "/") {
        cg.lines.push_back("  " + r + " = " + (signed_64 ? "sdiv" : "udiv") +
                           " i64 " + lv + ", " + rv);
        return ret64(r);
      }
      if (b->op == "%") {
        cg.lines.push_back("  " + r + " = " + (signed_64 ? "srem" : "urem") +
                           " i64 " + lv + ", " + rv);
        return ret64(r);
      }
      if (b->op == "&") {
        cg.lines.push_back("  " + r + " = and i64 " + lv + ", " + rv);
        return ret64(r);
      }
      if (b->op == "|") {
        cg.lines.push_back("  " + r + " = or i64 " + lv + ", " + rv);
        return ret64(r);
      }
      if (b->op == "^") {
        cg.lines.push_back("  " + r + " = xor i64 " + lv + ", " + rv);
        return ret64(r);
      }
      if (b->op == "<<") {
        cg.lines.push_back("  " + r + " = shl i64 " + lv + ", " + rv);
        return ret64(r);
      }
      if (b->op == ">>") {
        cg.lines.push_back("  " + r + " = " + (signed_64 ? "ashr" : "lshr") +
                           " i64 " + lv + ", " + rv);
        return ret64(r);
      }
      const char* pred = "eq";
      if (b->op == "==")
        pred = "eq";
      else if (b->op == "!=")
        pred = "ne";
      else if (b->op == "<")
        pred = signed_64 ? "slt" : "ult";
      else if (b->op == ">")
        pred = signed_64 ? "sgt" : "ugt";
      else if (b->op == "<=")
        pred = signed_64 ? "sle" : "ule";
      else
        pred = signed_64 ? "sge" : "uge";
      cg.lines.push_back("  " + r + " = icmp " + pred + " i64 " + lv + ", " +
                         rv);
      return {"i1", r};
    }
    auto arith = [&](const char* iop, const char* fop) {
      if (lty == "double")
        cg.lines.push_back("  " + r + " = " + fop + " double " + lv + ", " +
                           rv);
      else
        cg.lines.push_back("  " + r + " = " + iop + " i32 " + lv + ", " + rv);
      return std::pair<std::string, std::string>{lty == "double" ? "double"
                                                                : "i32",
                                                 r};
    };
    if (b->op == "+") return arith("add", "fadd");
    if (b->op == "-") return arith("sub", "fsub");
    if (b->op == "*") return arith("mul", "fmul");
    if (b->op == "/") return arith("sdiv", "fdiv");
    if (b->op == "%") {
      cg.lines.push_back("  " + r + " = srem i32 " + lv + ", " + rv);
      return {"i32", r};
    }
    if (b->op == "&") {
      cg.lines.push_back("  " + r + " = and i32 " + lv + ", " + rv);
      return {"i32", r};
    }
    if (b->op == "|") {
      cg.lines.push_back("  " + r + " = or i32 " + lv + ", " + rv);
      return {"i32", r};
    }
    if (b->op == "^") {
      cg.lines.push_back("  " + r + " = xor i32 " + lv + ", " + rv);
      return {"i32", r};
    }
    if (b->op == "<<") {
      cg.lines.push_back("  " + r + " = shl i32 " + lv + ", " + rv);
      return {"i32", r};
    }
    if (b->op == ">>") {
      cg.lines.push_back("  " + r + " = ashr i32 " + lv + ", " + rv);
      return {"i32", r};
    }

    if (lty == "double") {
      const char* pred = "==";
      if (b->op == "==")
        pred = "oeq";
      else if (b->op == "!=")
        pred = "one";
      else if (b->op == "<")
        pred = "olt";
      else if (b->op == ">")
        pred = "ogt";
      else if (b->op == "<=")
        pred = "ole";
      else
        pred = "oge";
      cg.lines.push_back("  " + r + " = fcmp " + pred + " double " + lv +
                         ", " + rv);
      return {"i1", r};
    }
    std::string pred = "eq";
    if (b->op == "==")
      pred = "eq";
    else if (b->op == "!=")
      pred = "ne";
    else if (b->op == "<")
      pred = "slt";
    else if (b->op == ">")
      pred = "sgt";
    else if (b->op == "<=")
      pred = "sle";
    else
      pred = "sge";
    cg.lines.push_back("  " + r + " = icmp " + pred + " i32 " + lv + ", " +
                       rv);
    return {"i1", r};
  }

  std::pair<std::string, std::string> emit_try(FnGen& cg, TryExpr* tr) {
    auto [ety, eval] = emit_expr(cg, tr->operand.get());
    TypePtr et;
    for (const auto& [ename, eptr] : enums_) {
      if (!is_unit_enum(eptr) && llvm_struct_ty_name(ename) == ety) {
        et = eptr;
        break;
      }
    }
    if (!et) {
      auto vit = val_types_.find(eval);
      if (vit != val_types_.end() && vit->second &&
          vit->second->kind == TypeKind::Enum)
        et = vit->second;
    }
    if (!et) throw std::runtime_error("'?' operand is not an enum in codegen");
    size_t ok_idx = et->variant_names.size();
    size_t err_idx = et->variant_names.size();
    for (size_t i = 0; i < et->variant_names.size(); ++i) {
      if (et->variant_names[i] == "Ok") ok_idx = i;
      if (et->variant_names[i] == "Err") err_idx = i;
    }
    std::string slot = "%try.val." + std::to_string(cg.tmp++);
    hoist_alloca(cg, slot, ety);
    cg.lines.push_back("  store " + ety + " " + eval + ", ptr " + slot);
    std::string tag = cg.fresh();
    cg.lines.push_back("  " + tag + " = extractvalue " + ety + " " + eval +
                       ", 0");
    std::string is_ok = cg.fresh();
    cg.lines.push_back("  " + is_ok + " = icmp eq i32 " + tag + ", " +
                       std::to_string(ok_idx));
    std::string ok_l = cg.label("try.ok");
    std::string err_l = cg.label("try.err");
    cg.lines.push_back("  br i1 " + is_ok + ", label %" + ok_l + ", label %" +
                       err_l);

    cg.lines.push_back(err_l + ":");
    const TypePtr& ret_et = cg.ret_type;
    std::string ret_ety = llvm_struct_ty_name(ret_et->enum_name);
    if (ret_et->enum_name == et->enum_name) {
      emit_defers(cg);
      cg.lines.push_back("  ret " + ety + " " + eval);
    } else {
      size_t ret_err_idx = 0;
      for (size_t i = 0; i < ret_et->variant_names.size(); ++i) {
        if (ret_et->variant_names[i] == "Err") {
          ret_err_idx = i;
          break;
        }
      }
      const auto& err_fields = et->variant_fields[err_idx];
      std::string err_pty = variant_payload_struct_ty(err_fields);
      std::string err_fty = llvm_type(err_fields[0]);
      std::string payp = cg.fresh();
      cg.lines.push_back("  " + payp + " = getelementptr inbounds " + ety +
                         ", ptr " + slot + ", i32 0, i32 1");
      std::string ep = cg.fresh();
      cg.lines.push_back("  " + ep + " = getelementptr inbounds " + err_pty +
                         ", ptr " + payp + ", i32 0, i32 0");
      std::string err_v = cg.fresh();
      cg.lines.push_back("  " + err_v + " = load " + err_fty + ", ptr " + ep);

      std::string rslot = "%try.ret." + std::to_string(cg.tmp++);
      hoist_alloca(cg, rslot, ret_ety);
      cg.lines.push_back("  store " + ret_ety + " zeroinitializer, ptr " +
                         rslot);
      std::string rtagp = cg.fresh();
      cg.lines.push_back("  " + rtagp + " = getelementptr inbounds " + ret_ety +
                         ", ptr " + rslot + ", i32 0, i32 0");
      cg.lines.push_back("  store i32 " + std::to_string(ret_err_idx) +
                         ", ptr " + rtagp);
      std::string rpayp = cg.fresh();
      cg.lines.push_back("  " + rpayp + " = getelementptr inbounds " + ret_ety +
                         ", ptr " + rslot + ", i32 0, i32 1");
      std::string rep = cg.fresh();
      cg.lines.push_back("  " + rep + " = getelementptr inbounds " + err_pty +
                         ", ptr " + rpayp + ", i32 0, i32 0");
      cg.lines.push_back("  store " + err_fty + " " + err_v + ", ptr " + rep);
      std::string rval = cg.fresh();
      cg.lines.push_back("  " + rval + " = load " + ret_ety + ", ptr " + rslot);
      emit_defers(cg);
      cg.lines.push_back("  ret " + ret_ety + " " + rval);
    }

    cg.lines.push_back(ok_l + ":");
    cg.terminated = false;
    const auto& ok_fields = et->variant_fields[ok_idx];
    if (ok_fields.empty()) return {"void", "0"};
    std::string ok_pty = variant_payload_struct_ty(ok_fields);
    std::string ok_fty = llvm_type(ok_fields[0]);
    std::string payp = cg.fresh();
    cg.lines.push_back("  " + payp + " = getelementptr inbounds " + ety +
                       ", ptr " + slot + ", i32 0, i32 1");
    std::string op = cg.fresh();
    cg.lines.push_back("  " + op + " = getelementptr inbounds " + ok_pty +
                       ", ptr " + payp + ", i32 0, i32 0");
    std::string ok_v = cg.fresh();
    cg.lines.push_back("  " + ok_v + " = load " + ok_fty + ", ptr " + op);
    if (ok_fields[0]->kind == TypeKind::Array)
      array_elem_ty_[ok_v] = llvm_type(ok_fields[0]->elem);
    if (ok_fields[0]->kind == TypeKind::Map ||
        ok_fields[0]->kind == TypeKind::I64 ||
        ok_fields[0]->kind == TypeKind::Enum)
      val_types_[ok_v] = ok_fields[0];
    return {ok_fty, ok_v};
  }

  std::pair<std::string, std::string> emit_method_call(
      FnGen& cg, FieldGet* fg, const std::vector<ExprPtr>& call_args) {
    const std::string& m = fg->field;
    if (m == "push" || m == "pop" || m == "clear" || m == "free") {
      bool is_arr_lval = false;
      if (auto* nm = dynamic_cast<Name*>(fg->base.get())) {
        auto it = cg.locals.find(nm->id);
        if (it != cg.locals.end() && it->second.first == "%Array")
          is_arr_lval = true;
      } else if (auto* bfg = dynamic_cast<FieldGet*>(fg->base.get())) {
        for (const auto& [sn, st] : structs_) {
          (void)sn;
          for (size_t i = 0; i < st->field_names.size(); ++i) {
            if (st->field_names[i] == bfg->field &&
                st->fields[i]->kind == TypeKind::Array) {
              is_arr_lval = true;
              break;
            }
          }
          if (is_arr_lval) break;
        }
      } else if (auto* ix = dynamic_cast<Index*>(fg->base.get())) {
        TypePtr bt = resolve_expr_type(cg, ix->base.get());
        if (bt && bt->kind == TypeKind::Array && bt->elem &&
            bt->elem->kind == TypeKind::Array) {
          is_arr_lval = true;
        } else if (!bt && resolve_array_elem_ty(cg, ix->base.get(), "") ==
                              "%Array") {
          is_arr_lval = true;
        }
      }
      if (is_arr_lval) {
        if (m == "clear") {
          auto [aty, arr_ptr] = emit_lvalue_ptr(cg, fg->base.get());
          (void)aty;
          std::string lp = cg.fresh();
          cg.lines.push_back(
              "  " + lp + " = getelementptr inbounds %Array, ptr " + arr_ptr +
              ", i32 0, i32 0");
          cg.lines.push_back("  store i32 0, ptr " + lp);
          return {"void", "0"};
        }
        if (m == "free") {
          auto [aty, arr_ptr] = emit_lvalue_ptr(cg, fg->base.get());
          (void)aty;
          cg.lines.push_back("  call void @mylang_arr_free(ptr " + arr_ptr +
                             ")");
          return {"void", "0"};
        }
        if (m == "push") {
          auto [aty, arr_ptr] = emit_lvalue_ptr(cg, fg->base.get());
          (void)aty;
          auto [vty, vval] = emit_expr(cg, call_args[0].get());
          std::string elem_ty;
          if (auto* nm = dynamic_cast<Name*>(fg->base.get())) {
            auto it = cg.array_elem.find(nm->id);
            if (it != cg.array_elem.end() && !it->second.empty())
              elem_ty = it->second;
            else {
              cg.array_elem[nm->id] = vty;
              elem_ty = vty;
            }
          } else {
            elem_ty = resolve_array_elem_ty(cg, fg->base.get(), "");
          }
          if (elem_ty == "i8" && vty == "i32") {
            std::string t = cg.fresh();
            cg.lines.push_back("  " + t + " = trunc i32 " + vval + " to i8");
            vval = t;
          } else if (elem_ty == "i64" && vty == "i32") {
            std::string z = cg.fresh();
            cg.lines.push_back("  " + z + " = zext i32 " + vval + " to i64");
            vval = z;
          }
          int esz = elem_byte_size(elem_ty);
          std::string slot = cg.fresh();
          cg.lines.push_back("  " + slot +
                             " = call ptr @mylang_arr_push_slot(ptr " +
                             arr_ptr + ", i32 " + std::to_string(esz) + ")");
          cg.lines.push_back("  store " + elem_ty + " " + vval + ", ptr " +
                             slot);
          return {"void", "0"};
        }
        auto [aty, arr_ptr] = emit_lvalue_ptr(cg, fg->base.get());
        (void)aty;
        std::string elem_ty = resolve_array_elem_ty(cg, fg->base.get(), "");
        int esz = elem_byte_size(elem_ty);
        std::string slot = cg.fresh();
        cg.lines.push_back("  " + slot +
                           " = call ptr @mylang_arr_pop_slot(ptr " + arr_ptr +
                           ", i32 " + std::to_string(esz) + ")");
        std::string v = cg.fresh();
        cg.lines.push_back("  " + v + " = load " + elem_ty + ", ptr " + slot);
        return {elem_ty, v};
      }
    }

    auto [bty, bval] = emit_expr(cg, fg->base.get());

    // 1. User-defined method on Struct or Enum
    std::string recv_type;
    for (const auto& [sname, st] : structs_) {
      (void)st;
      if (llvm_struct_ty_name(sname) == bty) {
        recv_type = sname;
        break;
      }
    }
    if (recv_type.empty()) {
      for (const auto& [ename, et] : enums_) {
        if (!is_unit_enum(et) && llvm_struct_ty_name(ename) == bty) {
          recv_type = ename;
          break;
        }
      }
    }
    if (recv_type.empty()) {
      auto vit = val_types_.find(bval);
      if (vit != val_types_.end() && vit->second &&
          vit->second->kind == TypeKind::Enum) {
        recv_type = vit->second->enum_name;
      }
    }
    if (!recv_type.empty()) {
      std::string fq = recv_type + "." + m;
      auto it = sigs_.find(fq);
      if (it == sigs_.end()) {
        auto sit = structs_.find(recv_type);
        if (sit != structs_.end()) {
          const TypePtr& st = sit->second;
          for (size_t i = 0; i < st->field_names.size(); ++i) {
            if (st->field_names[i] == m &&
                st->fields[i]->kind == TypeKind::Func) {
              std::string fv = cg.fresh();
              cg.lines.push_back("  " + fv + " = extractvalue " + bty + " " +
                                 bval + ", " + std::to_string(i));
              val_types_[fv] = st->fields[i];
              return emit_closure_call_val(cg, fv, st->fields[i], call_args);
            }
          }
        }
        throw std::runtime_error("unknown method '" + m + "' on '" + recv_type +
                                 "'");
      }
      const TypePtr& fty = it->second;
      std::string call_target = llvm_link_name(fq);
      std::ostringstream args;
      if (!fty->param_mut.empty() && fty->param_mut[0]) {
        auto [lty, lptr] = emit_lvalue_ptr(cg, fg->base.get());
        (void)lty;
        args << "ptr " << lptr;
      } else {
        args << bty << " " << bval;
      }
      for (size_t i = 0; i < call_args.size(); ++i) {
        args << ", ";
        if (i + 1 < fty->param_mut.size() && fty->param_mut[i + 1]) {
          auto [lty, lptr] = emit_lvalue_ptr(cg, call_args[i].get());
          (void)lty;
          args << "ptr " << lptr;
          continue;
        }
        auto [ty, v] = emit_expr(cg, call_args[i].get());
        const TypePtr& pt = fty->params[i + 1];
        if (pt->kind == TypeKind::Usize && ty == "i32") {
          std::string z = cg.fresh();
          cg.lines.push_back("  " + z + " = zext i32 " + v + " to i64");
          ty = "i64";
          v = z;
        } else if (pt->kind == TypeKind::I64 && ty == "i32") {
          std::string s = cg.fresh();
          cg.lines.push_back("  " + s + " = sext i32 " + v + " to i64");
          ty = "i64";
          v = s;
        } else if (pt->kind == TypeKind::U8 && ty == "i32") {
          std::string t = cg.fresh();
          cg.lines.push_back("  " + t + " = trunc i32 " + v + " to i8");
          ty = "i8";
          v = t;
        }
        args << ty << " " << v;
      }
      std::string my_ret = llvm_type(fty->ret);
      if (my_ret == "void") {
        cg.lines.push_back("  call void " + call_target + "(" + args.str() +
                           ")");
        return {"void", "0"};
      }
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = call " + my_ret + " " + call_target +
                         "(" + args.str() + ")");
      if (fty->ret->kind == TypeKind::Array)
        array_elem_ty_[r] = llvm_type(fty->ret->elem);
      if (fty->ret->kind == TypeKind::Map || fty->ret->kind == TypeKind::I64 ||
          fty->ret->kind == TypeKind::Enum)
        val_types_[r] = fty->ret;
      return {my_ret, r};
    }

    // 2. Builtin methods on Array
    if (bty == "%Array") {
      if (m == "len") {
        std::string n = cg.fresh();
        cg.lines.push_back("  " + n + " = extractvalue %Array " + bval + ", 0");
        return {"i32", n};
      }
      if (m == "cap") {
        std::string capv = cg.fresh();
        cg.lines.push_back("  " + capv + " = extractvalue %Array " + bval +
                           ", 1");
        return {"i32", capv};
      }
    }

    // 3. Builtin methods on Map / String
    if (bty == "ptr") {
      if (auto mt = resolve_map_type(cg, fg->base.get(), bval)) {
        if (m == "len") {
          std::string n = cg.fresh();
          cg.lines.push_back("  " + n + " = call i32 @mylang_map_len(ptr " +
                             bval + ")");
          return {"i32", n};
        }
        if (m == "clear") {
          cg.lines.push_back("  call void @mylang_map_clear(ptr " + bval + ")");
          return {"void", "0"};
        }
        if (m == "free") {
          cg.lines.push_back("  call void @mylang_map_free(ptr " + bval + ")");
          return {"void", "0"};
        }
        if (m == "has" || m == "del") {
          auto [kty, kval] = emit_expr(cg, call_args[0].get());
          auto km = map_key_meta(mt->key, kty);
          std::string kslot = store_map_key_slot(cg, kval, kty, km);
          std::string fn = m == "has" ? "@mylang_map_has" : "@mylang_map_del";
          std::string r = cg.fresh();
          cg.lines.push_back("  " + r + " = call i32 " + fn + "(ptr " + bval +
                             ", ptr " + kslot + ")");
          std::string b = cg.fresh();
          cg.lines.push_back("  " + b + " = icmp ne i32 " + r + ", 0");
          return {"i1", b};
        }
        if (m == "get") {
          auto [kty, kval] = emit_expr(cg, call_args[0].get());
          auto [dty, dval] = emit_expr(cg, call_args[1].get());
          auto km = map_key_meta(mt->key, kty);
          std::string kslot = store_map_key_slot(cg, kval, kty, km);
          std::string vty = (mt->val && mt->val->kind != TypeKind::Var)
                                ? llvm_type(mt->val)
                                : dty;
          if (vty == "i8" && dty == "i32") {
            std::string t = cg.fresh();
            cg.lines.push_back("  " + t + " = trunc i32 " + dval + " to i8");
            dval = t;
          } else if (vty == "i64" && dty == "i32") {
            std::string z = cg.fresh();
            cg.lines.push_back("  " + z + " = zext i32 " + dval + " to i64");
            dval = z;
          }
          std::string slot = cg.fresh();
          cg.lines.push_back("  " + slot +
                             " = call ptr @mylang_map_get_slot(ptr " + bval +
                             ", ptr " + kslot + ")");
          std::string res_slot = "%map.get." + std::to_string(cg.tmp++);
          hoist_alloca(cg, res_slot, vty);
          std::string isnull = cg.fresh();
          cg.lines.push_back("  " + isnull + " = icmp eq ptr " + slot +
                             ", null");
          std::string miss_l = cg.label("map.miss");
          std::string hit_l = cg.label("map.hit");
          std::string done_l = cg.label("map.done");
          cg.lines.push_back("  br i1 " + isnull + ", label %" + miss_l +
                             ", label %" + hit_l);
          cg.lines.push_back(miss_l + ":");
          cg.lines.push_back("  store " + vty + " " + dval + ", ptr " +
                             res_slot);
          cg.lines.push_back("  br label %" + done_l);
          cg.lines.push_back(hit_l + ":");
          std::string fv = cg.fresh();
          cg.lines.push_back("  " + fv + " = load " + vty + ", ptr " + slot);
          cg.lines.push_back("  store " + vty + " " + fv + ", ptr " + res_slot);
          cg.lines.push_back("  br label %" + done_l);
          cg.lines.push_back(done_l + ":");
          std::string out = cg.fresh();
          cg.lines.push_back("  " + out + " = load " + vty + ", ptr " +
                             res_slot);
          if (mt->val && mt->val->kind == TypeKind::Array)
            array_elem_ty_[out] = llvm_type(mt->val->elem);
          if (mt->val && (mt->val->kind == TypeKind::Map ||
                          mt->val->kind == TypeKind::I64 ||
                          mt->val->kind == TypeKind::Enum))
            val_types_[out] = mt->val;
          return {vty, out};
        }
        if (m == "keys" || m == "values") {
          std::string out_slot = "%map.kv." + std::to_string(cg.tmp++);
          hoist_alloca(cg, out_slot, "%Array");
          std::string fn =
              m == "keys" ? "@mylang_map_keys" : "@mylang_map_values";
          cg.lines.push_back("  call void " + fn + "(ptr " + bval + ", ptr " +
                             out_slot + ")");
          std::string res = cg.fresh();
          cg.lines.push_back("  " + res + " = load %Array, ptr " + out_slot);
          TypePtr et = m == "keys" ? mt->key : mt->val;
          if (et && et->kind != TypeKind::Var)
            array_elem_ty_[res] = llvm_type(et);
          return {"%Array", res};
        }
      }
      if (m == "len") {
        std::string n64 = cg.fresh();
        cg.lines.push_back("  " + n64 + " = call i64 @strlen(ptr " + bval + ")");
        std::string n32 = cg.fresh();
        cg.lines.push_back("  " + n32 + " = trunc i64 " + n64 + " to i32");
        return {"i32", n32};
      }
    }
    // Check if fg->field is a struct field of function type (obj.cb(args...)).
    for (auto& [sname, st] : structs_) {
      if (llvm_struct_ty_name(sname) != bty) continue;
      for (size_t i = 0; i < st->field_names.size(); ++i) {
        if (st->field_names[i] == m && st->fields[i]->kind == TypeKind::Func) {
          std::string fv = cg.fresh();
          cg.lines.push_back("  " + fv + " = extractvalue " + bty + " " + bval +
                             ", " + std::to_string(i));
          val_types_[fv] = st->fields[i];
          return emit_closure_call_val(cg, fv, st->fields[i], call_args);
        }
      }
    }

    throw std::runtime_error("unknown method '" + m + "' in codegen");
  }

  std::pair<std::string, std::string> emit_top_fn_closure(
      FnGen& cg, const std::string& fn_name) {
    auto it = sigs_.find(fn_name);
    if (it == sigs_.end())
      throw std::runtime_error("unknown function '" + fn_name + "'");
    const TypePtr& ft = it->second;
    std::string thunk_raw = "__thunk." + fn_name;
    std::string thunk_sym = llvm_fn_name(thunk_raw);
    if (emitted_thunks_.insert(thunk_raw).second) {
      std::string ret_ty = llvm_type(ft->ret);
      std::ostringstream th;
      th << "define " << ret_ty << " " << thunk_sym << "(ptr %__env";
      for (size_t i = 0; i < ft->params.size(); ++i) {
        th << ", " << llvm_type(ft->params[i]) << " %p" << i;
      }
      th << ") {\nentry:\n";
      std::ostringstream cargs;
      for (size_t i = 0; i < ft->params.size(); ++i) {
        if (i) cargs << ", ";
        cargs << llvm_type(ft->params[i]) << " %p" << i;
      }
      if (ret_ty == "void") {
        th << "  call void " << llvm_link_name(fn_name) << "(" << cargs.str()
           << ")\n  ret void\n}\n";
      } else {
        th << "  %r = call " << ret_ty << " " << llvm_link_name(fn_name) << "("
           << cargs.str() << ")\n  ret " << ret_ty << " %r\n}\n";
      }
      functions_.push_back(th.str());
    }
    std::string c0 = cg.fresh();
    cg.lines.push_back("  " + c0 + " = insertvalue %Closure undef, ptr " +
                       thunk_sym + ", 0");
    std::string c1 = cg.fresh();
    cg.lines.push_back("  " + c1 + " = insertvalue %Closure " + c0 +
                       ", ptr null, 1");
    val_types_[c1] = ft;
    return {"%Closure", c1};
  }

  std::pair<std::string, std::string> emit_lambda(FnGen& cg, Lambda* lam) {
    auto it = typed_.lambda_info.find(lam);
    if (it == typed_.lambda_info.end())
      throw std::runtime_error("missing type info for lambda");
    const LambdaInfo& info = it->second;
    const TypePtr& ft = info.type;
    int cid = next_closure_id_++;
    std::string fn_sym = "@__clos_" + std::to_string(cid);
    std::string env_ty = "%__env_" + std::to_string(cid);
    std::string env_ptr = "null";

    std::vector<bool> cap_is_boxed(info.captures.size(), false);
    if (!info.captures.empty()) {
      std::ostringstream td;
      td << env_ty << " = type { ";
      int off = 0, max_al = 1;
      for (size_t i = 0; i < info.captures.size(); ++i) {
        if (i) td << ", ";
        const std::string& cname = info.captures[i].first;
        const TypePtr& ct = info.captures[i].second;
        bool boxed = cg.boxed_vars.count(cname) != 0;
        cap_is_boxed[i] = boxed;
        if (boxed) {
          td << "ptr";
          int al = 8, sz = 8;
          max_al = std::max(max_al, al);
          off = (off + al - 1) / al * al;
          off += sz;
        } else {
          td << llvm_type(ct);
          int al = field_align_bytes(ct);
          int sz = field_size_bytes(ct);
          max_al = std::max(max_al, al);
          off = (off + al - 1) / al * al;
          off += sz;
        }
      }
      off = (off + max_al - 1) / max_al * max_al;
      if (off < 8) off = 8;
      td << " }";
      extra_type_defs_.push_back(td.str());

      env_ptr = cg.fresh("env");
      cg.lines.push_back("  " + env_ptr + " = call ptr @mylang_alloc(i64 " +
                         std::to_string(off) + ")");
      for (size_t i = 0; i < info.captures.size(); ++i) {
        const std::string& cname = info.captures[i].first;
        std::string gp = cg.fresh();
        cg.lines.push_back("  " + gp + " = getelementptr inbounds " + env_ty +
                           ", ptr " + env_ptr + ", i32 0, i32 " +
                           std::to_string(i));
        if (cap_is_boxed[i]) {
          std::string box_ptr = ensure_local(cg, cname, llvm_type(info.captures[i].second));
          cg.lines.push_back("  store ptr " + box_ptr + ", ptr " + gp);
        } else {
          auto [cty, cval] = load_var(cg, cname);
          cg.lines.push_back("  store " + cty + " " + cval + ", ptr " + gp);
        }
      }
    }

    // Emit the closure body function with isolated per-function SSA type maps
    auto saved_val_types = std::move(val_types_);
    auto saved_array_elem_ty = std::move(array_elem_ty_);
    val_types_.clear();
    array_elem_ty_.clear();
    FnGen icg;
    icg.name = cg.name;  // preserve module prefix for qualified lookups
    icg.ret_type = ft->ret;
    icg.ret_ty = llvm_type(ft->ret);
    compute_boxed_vars(lam->body, icg.boxed_vars);
    std::ostringstream hdr;
    hdr << "define " << icg.ret_ty << " " << fn_sym << "(ptr %__env";
    for (size_t i = 0; i < lam->params.size(); ++i) {
      std::string pname = lam->params[i].name;
      std::string ty = llvm_type(ft->params[i]);
      hdr << ", " << ty << " %" << pname;
      icg.locals[pname] = {ty, "%" + pname};
      icg.local_types[pname] = ft->params[i];
      if (ft->params[i]->kind == TypeKind::Array)
        icg.array_elem[pname] = llvm_type(ft->params[i]->elem);
    }
    hdr << ") {";
    icg.lines.push_back(hdr.str());
    icg.lines.push_back("fn.entry:");
    for (size_t i = 0; i < lam->params.size(); ++i) {
      const std::string& pname = lam->params[i].name;
      if (icg.boxed_vars.count(pname)) {
        ensure_local(icg, pname, llvm_type(ft->params[i]));
      }
    }

    for (size_t i = 0; i < info.captures.size(); ++i) {
      const std::string& cname = info.captures[i].first;
      const TypePtr& ct = info.captures[i].second;
      std::string cty = llvm_type(ct);
      std::string slot = "%loc.cap." + std::to_string(i) + "." + cname;
      if (cap_is_boxed[i]) {
        std::string gp = icg.fresh();
        icg.lines.push_back("  " + gp + " = getelementptr inbounds " + env_ty +
                            ", ptr %__env, i32 0, i32 " + std::to_string(i));
        icg.lines.push_back("  " + slot + " = load ptr, ptr " + gp);
        icg.boxed_vars.insert(cname);
      } else {
        icg.lines.push_back("  " + slot + " = getelementptr inbounds " + env_ty +
                            ", ptr %__env, i32 0, i32 " + std::to_string(i));
      }
      icg.locals[cname] = {cty, slot};
      icg.local_types[cname] = ct;
      if (ct->kind == TypeKind::Array)
        icg.array_elem[cname] = llvm_type(ct->elem);
    }

    for (auto& st : lam->body) {
      if (icg.terminated) break;
      emit_stmt(icg, st.get());
    }
    if (!icg.terminated) {
      emit_defers(icg);
      if (icg.ret_ty == "void")
        icg.lines.push_back("  ret void");
      else if (icg.ret_ty == "ptr")
        icg.lines.push_back("  ret ptr null");
      else if (icg.ret_ty == "double")
        icg.lines.push_back("  ret double 0.0");
      else if (!icg.ret_ty.empty() && icg.ret_ty[0] == '%')
        icg.lines.push_back("  ret " + icg.ret_ty + " zeroinitializer");
      else
        icg.lines.push_back("  ret " + icg.ret_ty + " 0");
    }
    icg.lines.push_back("}");
    std::ostringstream body;
    for (auto& l : icg.lines) body << l << "\n";
    functions_.push_back(body.str());
    val_types_ = std::move(saved_val_types);
    array_elem_ty_ = std::move(saved_array_elem_ty);

    std::string c0 = cg.fresh();
    cg.lines.push_back("  " + c0 + " = insertvalue %Closure undef, ptr " +
                       fn_sym + ", 0");
    std::string c1 = cg.fresh();
    cg.lines.push_back("  " + c1 + " = insertvalue %Closure " + c0 +
                       ", ptr " + env_ptr + ", 1");
    val_types_[c1] = ft;
    return {"%Closure", c1};
  }

  std::pair<std::string, std::string> emit_closure_call_val(
      FnGen& cg, const std::string& clos_val, const TypePtr& fty,
      const std::vector<ExprPtr>& call_args) {
    if (!fty || fty->kind != TypeKind::Func)
      throw std::runtime_error("missing function signature for indirect call");
    std::string fn_p = cg.fresh();
    cg.lines.push_back("  " + fn_p + " = extractvalue %Closure " + clos_val +
                       ", 0");
    std::string env_p = cg.fresh();
    cg.lines.push_back("  " + env_p + " = extractvalue %Closure " + clos_val +
                       ", 1");
    std::ostringstream args;
    args << "ptr " << env_p;
    for (size_t i = 0; i < call_args.size(); ++i) {
      auto [ty, v] = emit_expr(cg, call_args[i].get());
      const TypePtr& pt = fty->params[i];
      if (pt->kind == TypeKind::Usize && ty == "i32") {
        std::string z = cg.fresh();
        cg.lines.push_back("  " + z + " = zext i32 " + v + " to i64");
        ty = "i64";
        v = z;
      } else if (pt->kind == TypeKind::I64 && ty == "i32") {
        std::string s = cg.fresh();
        cg.lines.push_back("  " + s + " = sext i32 " + v + " to i64");
        ty = "i64";
        v = s;
      } else if (pt->kind == TypeKind::U8 && ty == "i32") {
        std::string t = cg.fresh();
        cg.lines.push_back("  " + t + " = trunc i32 " + v + " to i8");
        ty = "i8";
        v = t;
      }
      args << ", " << ty << " " << v;
    }
    std::string my_ret = llvm_type(fty->ret);
    if (my_ret == "void") {
      cg.lines.push_back("  call void " + fn_p + "(" + args.str() + ")");
      return {"void", "0"};
    }
    std::string r = cg.fresh();
    cg.lines.push_back("  " + r + " = call " + my_ret + " " + fn_p + "(" +
                       args.str() + ")");
    if (fty->ret->kind == TypeKind::Array)
      array_elem_ty_[r] = llvm_type(fty->ret->elem);
    if (fty->ret->kind == TypeKind::Map || fty->ret->kind == TypeKind::I64 ||
        fty->ret->kind == TypeKind::Enum || fty->ret->kind == TypeKind::Func ||
        fty->ret->kind == TypeKind::Array)
      val_types_[r] = fty->ret;
    return {my_ret, r};
  }

  std::pair<std::string, std::string> emit_indirect_call(FnGen& cg, Call* c) {
    auto [cty, cval] = emit_expr(cg, c->func.get());
    if (cty != "%Closure")
      throw std::runtime_error("indirect call on non-closure value");
    TypePtr fty;
    auto vit = val_types_.find(cval);
    if (vit != val_types_.end()) fty = vit->second;
    if (!fty) {
      if (auto* nm = dynamic_cast<Name*>(c->func.get())) {
        auto lit = cg.local_types.find(nm->id);
        if (lit != cg.local_types.end()) fty = lit->second;
      }
    }
    return emit_closure_call_val(cg, cval, fty, c->args);
  }

  std::pair<std::string, std::string> emit_call(FnGen& cg, Call* c) {
    if (auto [et, vidx] = resolve_enum_variant_cg(cg, c->func.get()); et) {
      return emit_enum_construct(cg, et, vidx, c->args);
    }
    if (auto* nm = dynamic_cast<Name*>(c->func.get())) {
      if (cg.locals.count(nm->id)) return emit_indirect_call(cg, c);
    }
    std::string qname = callee_name(c->func.get());
    if (qname.empty()) {
      if (auto* fg = dynamic_cast<FieldGet*>(c->func.get()))
        return emit_method_call(cg, fg, c->args);
      return emit_indirect_call(cg, c);
    }
    std::string mod_prefix = mod_prefix_of(cg);
    std::string struct_qname = qname;
    if (!structs_.count(struct_qname) && !mod_prefix.empty() &&
        structs_.count(mod_prefix + qname))
      struct_qname = mod_prefix + qname;
    if (structs_.count(struct_qname)) {
      auto st = structs_[struct_qname];
      std::string sty = llvm_struct_ty_name(struct_qname);
      std::string cur = "undef";
      for (size_t i = 0; i < c->args.size(); ++i) {
        auto [aty, aval] = emit_expr(cg, c->args[i].get());
        std::string fty = llvm_type(st->fields[i]);
        if (fty == "i64" && aty == "i32") {
          std::string z = cg.fresh();
          cg.lines.push_back("  " + z + " = zext i32 " + aval + " to i64");
          aval = z;
        } else if (fty == "i8" && aty == "i32") {
          std::string t = cg.fresh();
          cg.lines.push_back("  " + t + " = trunc i32 " + aval + " to i8");
          aval = t;
        }
        std::string nxt = cg.fresh();
        cg.lines.push_back("  " + nxt + " = insertvalue " + sty + " " + cur +
                           ", " + fty + " " + aval + ", " +
                           std::to_string(i));
        cur = nxt;
      }
      if (c->args.empty()) cur = "undef";
      return {sty, cur};
    }
    if (qname == "is_null") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = icmp eq ptr " + p + ", null");
      return {"i1", r};
    }
    if (qname == "ptr_to_int") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string w = cg.fresh();
      cg.lines.push_back("  " + w + " = ptrtoint ptr " + p + " to i64");
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = trunc i64 " + w + " to i32");
      return {"i32", r};
    }
    if (qname == "int_to_ptr") {
      auto [ity, i] = emit_expr(cg, c->args[0].get());
      (void)ity;
      std::string w = cg.fresh();
      cg.lines.push_back("  " + w + " = zext i32 " + i + " to i64");
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = inttoptr i64 " + w + " to ptr");
      return {"ptr", r};
    }
    if (qname == "ptr_to_usize") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = ptrtoint ptr " + p + " to i64");
      return {"i64", r};
    }
    if (qname == "usize_to_ptr") {
      auto [uty, u] = emit_expr(cg, c->args[0].get());
      std::string w = u;
      if (uty == "i32") {
        w = cg.fresh();
        cg.lines.push_back("  " + w + " = zext i32 " + u + " to i64");
      }
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = inttoptr i64 " + w + " to ptr");
      return {"ptr", r};
    }
    if (qname == "ptr_add") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      auto [oty, o] = emit_expr(cg, c->args[1].get());
      (void)pty;
      std::string off64 = o;
      if (oty == "i32") {
        off64 = cg.fresh();
        cg.lines.push_back("  " + off64 + " = sext i32 " + o + " to i64");
      }
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = getelementptr i8, ptr " + p + ", i64 " +
                         off64);
      return {"ptr", r};
    }
    if (qname == "load_u8") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string b = cg.fresh();
      cg.lines.push_back("  " + b + " = load i8, ptr " + p);
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = zext i8 " + b + " to i32");
      return {"i32", r};
    }
    if (qname == "store_u8") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      auto [vty, v] = emit_expr(cg, c->args[1].get());
      (void)pty;
      std::string b = v;
      if (vty != "i8") {
        b = cg.fresh();
        cg.lines.push_back("  " + b + " = trunc " + vty + " " + v + " to i8");
      }
      cg.lines.push_back("  store i8 " + b + ", ptr " + p);
      return {"void", "0"};
    }
    if (qname == "load_i32") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = load i32, ptr " + p);
      return {"i32", r};
    }
    if (qname == "store_i32") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      auto [vty, v] = emit_expr(cg, c->args[1].get());
      (void)pty;
      (void)vty;
      cg.lines.push_back("  store i32 " + v + ", ptr " + p);
      return {"void", "0"};
    }
    if (qname == "ptr_diff") {
      auto [aty, a] = emit_expr(cg, c->args[0].get());
      auto [bty, b] = emit_expr(cg, c->args[1].get());
      (void)aty;
      (void)bty;
      std::string ia = cg.fresh();
      std::string ib = cg.fresh();
      std::string r = cg.fresh();
      cg.lines.push_back("  " + ia + " = ptrtoint ptr " + a + " to i64");
      cg.lines.push_back("  " + ib + " = ptrtoint ptr " + b + " to i64");
      cg.lines.push_back("  " + r + " = sub i64 " + ia + ", " + ib);
      return {"i64", r};
    }
    if (qname == "load_u16") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string raw = cg.fresh();
      std::string r = cg.fresh();
      cg.lines.push_back("  " + raw + " = load i16, ptr " + p);
      cg.lines.push_back("  " + r + " = zext i16 " + raw + " to i32");
      return {"i32", r};
    }
    if (qname == "store_u16" || qname == "store_i16") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      auto [vty, v] = emit_expr(cg, c->args[1].get());
      (void)pty;
      (void)vty;
      std::string t = cg.fresh();
      cg.lines.push_back("  " + t + " = trunc i32 " + v + " to i16");
      cg.lines.push_back("  store i16 " + t + ", ptr " + p);
      return {"void", "0"};
    }
    if (qname == "load_i16") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string raw = cg.fresh();
      std::string r = cg.fresh();
      cg.lines.push_back("  " + raw + " = load i16, ptr " + p);
      cg.lines.push_back("  " + r + " = sext i16 " + raw + " to i32");
      return {"i32", r};
    }
    if (qname == "load_i64") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = load i64, ptr " + p);
      return {"i64", r};
    }
    if (qname == "store_i64") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      auto [vty, v] = emit_expr(cg, c->args[1].get());
      (void)pty;
      std::string v64 = v;
      if (vty == "i32") {
        v64 = cg.fresh();
        cg.lines.push_back("  " + v64 + " = sext i32 " + v + " to i64");
      }
      cg.lines.push_back("  store i64 " + v64 + ", ptr " + p);
      return {"void", "0"};
    }
    if (qname == "load_f32") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string raw = cg.fresh();
      std::string r = cg.fresh();
      cg.lines.push_back("  " + raw + " = load float, ptr " + p);
      cg.lines.push_back("  " + r + " = fpext float " + raw + " to double");
      return {"double", r};
    }
    if (qname == "store_f32") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      auto [vty, v] = emit_expr(cg, c->args[1].get());
      (void)pty;
      (void)vty;
      std::string t = cg.fresh();
      cg.lines.push_back("  " + t + " = fptrunc double " + v + " to float");
      cg.lines.push_back("  store float " + t + ", ptr " + p);
      return {"void", "0"};
    }
    if (qname == "load_ptr") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = load ptr, ptr " + p);
      return {"ptr", r};
    }
    if (qname == "store_ptr") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      auto [vty, v] = emit_expr(cg, c->args[1].get());
      (void)pty;
      (void)vty;
      cg.lines.push_back("  store ptr " + v + ", ptr " + p);
      return {"void", "0"};
    }
    if (qname == "null") {
      return {"ptr", "null"};
    }
    if (qname == "ptr_to_str" || qname == "str_to_ptr") {
      auto [ty, val] = emit_expr(cg, c->args[0].get());
      (void)ty;
      return {"ptr", val};
    }
    if (qname == "load_f64") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = load double, ptr " + p);
      return {"double", r};
    }
    if (qname == "store_f64") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      auto [vty, v] = emit_expr(cg, c->args[1].get());
      (void)pty;
      (void)vty;
      cg.lines.push_back("  store double " + v + ", ptr " + p);
      return {"void", "0"};
    }
    if (qname == "load_usize") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      (void)pty;
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = load i64, ptr " + p);
      return {"i64", r};
    }
    if (qname == "store_usize") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      auto [vty, v] = emit_expr(cg, c->args[1].get());
      (void)pty;
      std::string v64 = v;
      if (vty == "i32") {
        v64 = cg.fresh();
        cg.lines.push_back("  " + v64 + " = zext i32 " + v + " to i64");
      }
      cg.lines.push_back("  store i64 " + v64 + ", ptr " + p);
      return {"void", "0"};
    }
    if (qname == "array_ptr") {
      auto [aty, aval] = emit_expr(cg, c->args[0].get());
      (void)aty;
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = extractvalue %Array " + aval + ", 2");
      return {"ptr", r};
    }
    if (qname == "sizeof") {
      std::string tname = callee_name(c->args[0].get());
      int sz = 0;
      if (tname == "int")
        sz = 4;
      else if (tname == "i64" || tname == "usize" || tname == "float" ||
               tname == "str" || tname == "ptr")
        sz = 8;
      else if (tname == "bool" || tname == "u8")
        sz = 1;
      else {
        auto sit = struct_bytes_.find(tname);
        if (sit == struct_bytes_.end() && !mod_prefix.empty())
          sit = struct_bytes_.find(mod_prefix + tname);
        if (sit != struct_bytes_.end()) {
          sz = sit->second;
        } else {
          auto eit = enum_bytes_.find(tname);
          if (eit == enum_bytes_.end() && !mod_prefix.empty())
            eit = enum_bytes_.find(mod_prefix + tname);
          if (eit == enum_bytes_.end())
            throw std::runtime_error("unknown type in sizeof: " + tname);
          sz = eit->second;
        }
      }
      return {"i64", std::to_string(sz)};
    }
    if (qname == "alignof") {
      std::string tname = callee_name(c->args[0].get());
      int al = 1;
      if (tname == "int")
        al = 4;
      else if (tname == "i64" || tname == "usize" || tname == "float" ||
               tname == "str" || tname == "ptr")
        al = 8;
      else if (tname == "bool" || tname == "u8")
        al = 1;
      else {
        auto sit = struct_aligns_.find(tname);
        if (sit == struct_aligns_.end() && !mod_prefix.empty())
          sit = struct_aligns_.find(mod_prefix + tname);
        if (sit != struct_aligns_.end()) {
          al = sit->second;
        } else {
          auto eit = enum_aligns_.find(tname);
          if (eit == enum_aligns_.end() && !mod_prefix.empty())
            eit = enum_aligns_.find(mod_prefix + tname);
          if (eit == enum_aligns_.end())
            throw std::runtime_error("unknown type in alignof: " + tname);
          al = eit->second;
        }
      }
      return {"i64", std::to_string(al)};
    }
    if (qname == "offsetof") {
      std::string tname = callee_name(c->args[0].get());
      std::string fname = callee_name(c->args[1].get());
      auto sit = struct_field_offsets_.find(tname);
      if (sit == struct_field_offsets_.end() && !mod_prefix.empty())
        sit = struct_field_offsets_.find(mod_prefix + tname);
      if (sit == struct_field_offsets_.end())
        throw std::runtime_error("unknown struct in offsetof: " + tname);
      auto fit = sit->second.find(fname);
      if (fit == sit->second.end())
        throw std::runtime_error("unknown field in offsetof: " + tname + "." +
                                 fname);
      return {"i64", std::to_string(fit->second)};
    }
    if (qname == "u8") {
      auto [aty, aval] = emit_expr(cg, c->args[0].get());
      if (aty == "i8") return {"i8", aval};
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = trunc " + aty + " " + aval + " to i8");
      return {"i8", r};
    }
    if (qname == "bytes_from_ptr") {
      auto [pty, p] = emit_expr(cg, c->args[0].get());
      auto [lty, lv] = emit_expr(cg, c->args[1].get());
      (void)pty;
      std::string l32 = lv;
      if (lty == "i64") {
        l32 = cg.fresh();
        cg.lines.push_back("  " + l32 + " = trunc i64 " + lv + " to i32");
      }
      std::string a0 = cg.fresh();
      cg.lines.push_back("  " + a0 + " = insertvalue %Array undef, i32 " + l32 +
                         ", 0");
      std::string a1 = cg.fresh();
      cg.lines.push_back("  " + a1 + " = insertvalue %Array " + a0 + ", i32 " +
                         l32 + ", 1");
      std::string a2 = cg.fresh();
      cg.lines.push_back("  " + a2 + " = insertvalue %Array " + a1 + ", ptr " +
                         p + ", 2");
      array_elem_ty_[a2] = "i8";
      return {"%Array", a2};
    }
    if (qname == "addr_of") {
      auto [ty, ptr] = emit_lvalue_ptr(cg, c->args[0].get());
      (void)ty;
      return {"ptr", ptr};
    }
    if (qname == "fn_ptr") {
      std::string fname = callee_name(c->args[0].get());
      return {"ptr", llvm_link_name(fname)};
    }
    if (qname == "dlopen") {
      auto [aty, aval] = emit_expr(cg, c->args[0].get());
      (void)aty;
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = call ptr @mylang_dlopen(ptr " + aval +
                         ")");
      return {"ptr", r};
    }
    if (qname == "dlsym") {
      auto [hty, h] = emit_expr(cg, c->args[0].get());
      auto [nty, n] = emit_expr(cg, c->args[1].get());
      (void)hty;
      (void)nty;
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = call ptr @mylang_dlsym(ptr " + h +
                         ", ptr " + n + ")");
      return {"ptr", r};
    }
    if (qname == "dlclose") {
      auto [hty, h] = emit_expr(cg, c->args[0].get());
      (void)hty;
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = call i32 @mylang_dlclose(ptr " + h +
                         ")");
      return {"i32", r};
    }
    if (qname == "dlerror") {
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = call ptr @mylang_dlerror()");
      return {"ptr", r};
    }
    if (const RawCallSpec* rc = find_raw_call_spec(qname)) {
      auto [fty, fp] = emit_expr(cg, c->args[0].get());
      (void)fty;
      std::ostringstream cargs;
      for (size_t i = 0; i < rc->params.size(); ++i) {
        if (i) cargs << ", ";
        auto [ty, v] = emit_expr(cg, c->args[i + 1].get());
        auto pt = Type::make(rc->params[i]);
        std::string aty = llvm_ffi_type(pt);
        if (rc->params[i] == TypeKind::Usize && ty == "i32") {
          std::string z = cg.fresh();
          cg.lines.push_back("  " + z + " = zext i32 " + v + " to i64");
          v = z;
        }
        cargs << aty << " " << v;
      }
      emit_ffie_null_check(cg, fp, qname);
      std::string rty = llvm_ffi_type(Type::make(rc->ret));
      if (rty == "void") {
        cg.lines.push_back("  call void " + fp + "(" + cargs.str() + ")");
        return {"void", "0"};
      }
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = call " + rty + " " + fp + "(" +
                         cargs.str() + ")");
      return {rty, r};
    }
    if (qname == "print") {
      auto [aty, aval] = emit_expr(cg, c->args[0].get());
      std::string fmt = cg.fresh();
      if (aty == "i32") {
        cg.lines.push_back("  " + fmt +
                           " = getelementptr inbounds i8, ptr @.fmt.int, i64 0");
        std::string ignore = cg.fresh();
        cg.lines.push_back("  " + ignore +
                           " = call i32 (ptr, ...) @printf(ptr " + fmt +
                           ", i32 " + aval + ")");
      } else if (aty == "i8") {
        std::string z = cg.fresh();
        cg.lines.push_back("  " + z + " = zext i8 " + aval + " to i32");
        cg.lines.push_back("  " + fmt +
                           " = getelementptr inbounds i8, ptr @.fmt.int, i64 0");
        std::string ignore = cg.fresh();
        cg.lines.push_back("  " + ignore +
                           " = call i32 (ptr, ...) @printf(ptr " + fmt +
                           ", i32 " + z + ")");
      } else if (aty == "i64") {
        const char* fmt_sym =
            is_signed_i64(aval) ? "@.fmt.i64" : "@.fmt.usize";
        cg.lines.push_back("  " + fmt + " = getelementptr inbounds i8, ptr " +
                           fmt_sym + ", i64 0");
        std::string ignore = cg.fresh();
        cg.lines.push_back("  " + ignore +
                           " = call i32 (ptr, ...) @printf(ptr " + fmt +
                           ", i64 " + aval + ")");
      } else if (aty == "double") {
        cg.lines.push_back(
            "  " + fmt +
            " = getelementptr inbounds i8, ptr @.fmt.float, i64 0");
        std::string ignore = cg.fresh();
        cg.lines.push_back("  " + ignore +
                           " = call i32 (ptr, ...) @printf(ptr " + fmt +
                           ", double " + aval + ")");
      } else if (aty == "i1") {
        std::string z = cg.fresh();
        cg.lines.push_back("  " + z + " = zext i1 " + aval + " to i32");
        cg.lines.push_back(
            "  " + fmt +
            " = getelementptr inbounds i8, ptr @.fmt.bool, i64 0");
        std::string ignore = cg.fresh();
        cg.lines.push_back("  " + ignore +
                           " = call i32 (ptr, ...) @printf(ptr " + fmt +
                           ", i32 " + z + ")");
      } else if (aty == "ptr") {
        cg.lines.push_back("  " + fmt +
                           " = getelementptr inbounds i8, ptr @.fmt.str, i64 0");
        std::string ignore = cg.fresh();
        cg.lines.push_back("  " + ignore +
                           " = call i32 (ptr, ...) @printf(ptr " + fmt +
                           ", ptr " + aval + ")");
      } else
        throw std::runtime_error("cannot print type");
      return {"void", "0"};
    }
    if (qname == "len") {
      auto [aty, aval] = emit_expr(cg, c->args[0].get());
      if (aty == "ptr") {
        if (resolve_map_type(cg, c->args[0].get(), aval)) {
          std::string n = cg.fresh();
          cg.lines.push_back("  " + n + " = call i32 @mylang_map_len(ptr " +
                             aval + ")");
          return {"i32", n};
        }
        std::string n64 = cg.fresh();
        cg.lines.push_back("  " + n64 + " = call i64 @strlen(ptr " + aval +
                           ")");
        std::string n32 = cg.fresh();
        cg.lines.push_back("  " + n32 + " = trunc i64 " + n64 + " to i32");
        return {"i32", n32};
      }
      std::string n = cg.fresh();
      cg.lines.push_back("  " + n + " = extractvalue %Array " + aval + ", 0");
      return {"i32", n};
    }
    if (qname == "has" || qname == "del") {
      auto [mty, mval] = emit_expr(cg, c->args[0].get());
      (void)mty;
      auto [kty, kval] = emit_expr(cg, c->args[1].get());
      auto mt = resolve_map_type(cg, c->args[0].get(), mval);
      auto km = map_key_meta(mt ? mt->key : nullptr, kty);
      std::string kslot = store_map_key_slot(cg, kval, kty, km);
      std::string fn = qname == "has" ? "@mylang_map_has" : "@mylang_map_del";
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = call i32 " + fn + "(ptr " + mval +
                         ", ptr " + kslot + ")");
      std::string b = cg.fresh();
      cg.lines.push_back("  " + b + " = icmp ne i32 " + r + ", 0");
      return {"i1", b};
    }
    if (qname == "get") {
      auto [mty, mval] = emit_expr(cg, c->args[0].get());
      (void)mty;
      auto [kty, kval] = emit_expr(cg, c->args[1].get());
      auto [dty, dval] = emit_expr(cg, c->args[2].get());
      auto mt = resolve_map_type(cg, c->args[0].get(), mval);
      auto km = map_key_meta(mt ? mt->key : nullptr, kty);
      std::string kslot = store_map_key_slot(cg, kval, kty, km);
      std::string vty =
          (mt && mt->val && mt->val->kind != TypeKind::Var) ? llvm_type(mt->val)
                                                            : dty;
      if (vty == "i8" && dty == "i32") {
        std::string t = cg.fresh();
        cg.lines.push_back("  " + t + " = trunc i32 " + dval + " to i8");
        dval = t;
      } else if (vty == "i64" && dty == "i32") {
        std::string z = cg.fresh();
        cg.lines.push_back("  " + z + " = zext i32 " + dval + " to i64");
        dval = z;
      }
      std::string slot = cg.fresh();
      cg.lines.push_back("  " + slot + " = call ptr @mylang_map_get_slot(ptr " +
                         mval + ", ptr " + kslot + ")");
      std::string res_slot = "%map.get." + std::to_string(cg.tmp++);
      hoist_alloca(cg, res_slot, vty);
      std::string isnull = cg.fresh();
      cg.lines.push_back("  " + isnull + " = icmp eq ptr " + slot + ", null");
      std::string miss_l = cg.label("map.miss");
      std::string hit_l = cg.label("map.hit");
      std::string done_l = cg.label("map.done");
      cg.lines.push_back("  br i1 " + isnull + ", label %" + miss_l +
                         ", label %" + hit_l);
      cg.lines.push_back(miss_l + ":");
      cg.lines.push_back("  store " + vty + " " + dval + ", ptr " + res_slot);
      cg.lines.push_back("  br label %" + done_l);
      cg.lines.push_back(hit_l + ":");
      std::string fv = cg.fresh();
      cg.lines.push_back("  " + fv + " = load " + vty + ", ptr " + slot);
      cg.lines.push_back("  store " + vty + " " + fv + ", ptr " + res_slot);
      cg.lines.push_back("  br label %" + done_l);
      cg.lines.push_back(done_l + ":");
      std::string out = cg.fresh();
      cg.lines.push_back("  " + out + " = load " + vty + ", ptr " + res_slot);
      if (mt && mt->val && mt->val->kind == TypeKind::Array)
        array_elem_ty_[out] = llvm_type(mt->val->elem);
      if (mt && mt->val && mt->val->kind == TypeKind::Map)
        val_types_[out] = mt->val;
      return {vty, out};
    }
    if (qname == "keys" || qname == "values") {
      auto [mty, mval] = emit_expr(cg, c->args[0].get());
      (void)mty;
      auto mt = resolve_map_type(cg, c->args[0].get(), mval);
      std::string out_slot = "%map.kv." + std::to_string(cg.tmp++);
      hoist_alloca(cg, out_slot, "%Array");
      std::string fn =
          qname == "keys" ? "@mylang_map_keys" : "@mylang_map_values";
      cg.lines.push_back("  call void " + fn + "(ptr " + mval + ", ptr " +
                         out_slot + ")");
      std::string res = cg.fresh();
      cg.lines.push_back("  " + res + " = load %Array, ptr " + out_slot);
      if (mt) {
        TypePtr et = qname == "keys" ? mt->key : mt->val;
        if (et && et->kind != TypeKind::Var)
          array_elem_ty_[res] = llvm_type(et);
      }
      return {"%Array", res};
    }
    if (qname == "cap") {
      auto [aty, aval] = emit_expr(cg, c->args[0].get());
      (void)aty;
      std::string capv = cg.fresh();
      cg.lines.push_back("  " + capv + " = extractvalue %Array " + aval +
                         ", 1");
      return {"i32", capv};
    }
    if (qname == "push") {
      auto [aty, arr_ptr] = emit_lvalue_ptr(cg, c->args[0].get());
      (void)aty;
      auto [vty, vval] = emit_expr(cg, c->args[1].get());
      std::string elem_ty;
      if (auto* nm = dynamic_cast<Name*>(c->args[0].get())) {
        auto it = cg.array_elem.find(nm->id);
        if (it != cg.array_elem.end() && !it->second.empty())
          elem_ty = it->second;
        else {
          cg.array_elem[nm->id] = vty;
          elem_ty = vty;
        }
      } else {
        elem_ty = resolve_array_elem_ty(cg, c->args[0].get(), "");
      }
      if (elem_ty == "i8" && vty == "i32") {
        std::string t = cg.fresh();
        cg.lines.push_back("  " + t + " = trunc i32 " + vval + " to i8");
        vval = t;
      } else if (elem_ty == "i64" && vty == "i32") {
        std::string z = cg.fresh();
        cg.lines.push_back("  " + z + " = zext i32 " + vval + " to i64");
        vval = z;
      }
      int esz = elem_byte_size(elem_ty);
      std::string slot = cg.fresh();
      cg.lines.push_back("  " + slot +
                         " = call ptr @mylang_arr_push_slot(ptr " + arr_ptr +
                         ", i32 " + std::to_string(esz) + ")");
      cg.lines.push_back("  store " + elem_ty + " " + vval + ", ptr " + slot);
      return {"void", "0"};
    }
    if (qname == "pop") {
      auto [aty, arr_ptr] = emit_lvalue_ptr(cg, c->args[0].get());
      (void)aty;
      std::string elem_ty = resolve_array_elem_ty(cg, c->args[0].get(), "");
      int esz = elem_byte_size(elem_ty);
      std::string slot = cg.fresh();
      cg.lines.push_back("  " + slot +
                         " = call ptr @mylang_arr_pop_slot(ptr " + arr_ptr +
                         ", i32 " + std::to_string(esz) + ")");
      std::string v = cg.fresh();
      cg.lines.push_back("  " + v + " = load " + elem_ty + ", ptr " + slot);
      return {elem_ty, v};
    }
    if (qname == "splice") {
      auto [t0, v0] = emit_expr(cg, c->args[0].get());
      auto [t1, lo] = emit_expr(cg, c->args[1].get());
      auto [t2, hi] = emit_expr(cg, c->args[2].get());
      auto [t3, repl] = emit_expr(cg, c->args[3].get());
      (void)t1;
      (void)t2;
      (void)t3;
      if (t0 == "ptr") {
        std::string r = cg.fresh();
        cg.lines.push_back("  " + r + " = call ptr @mylang_str_splice(ptr " +
                           v0 + ", i32 " + lo + ", i32 " + hi + ", ptr " +
                           repl + ")");
        return {"ptr", r};
      }
      std::string elem_ty = resolve_array_elem_ty(cg, c->args[0].get(), v0);
      if (elem_ty == "i32" && array_elem_ty_.count(repl) &&
          !array_elem_ty_[repl].empty())
        elem_ty = array_elem_ty_[repl];
      int esz = elem_byte_size(elem_ty);
      std::string s_slot = "%sp.src." + std::to_string(cg.tmp++);
      std::string r_slot = "%sp.rep." + std::to_string(cg.tmp++);
      std::string o_slot = "%sp.out." + std::to_string(cg.tmp++);
      hoist_alloca(cg, s_slot, "%Array");
      hoist_alloca(cg, r_slot, "%Array");
      hoist_alloca(cg, o_slot, "%Array");
      cg.lines.push_back("  store %Array " + v0 + ", ptr " + s_slot);
      cg.lines.push_back("  store %Array " + repl + ", ptr " + r_slot);
      cg.lines.push_back("  call void @mylang_arr_splice(ptr " + s_slot +
                         ", i32 " + lo + ", i32 " + hi + ", ptr " + r_slot +
                         ", i32 " + std::to_string(esz) + ", ptr " + o_slot +
                         ")");
      std::string res = cg.fresh();
      cg.lines.push_back("  " + res + " = load %Array, ptr " + o_slot);
      array_elem_ty_[res] = elem_ty;
      return {"%Array", res};
    }
    if (qname == "splice_mut") {
      auto [aty, arr_ptr] = emit_lvalue_ptr(cg, c->args[0].get());
      (void)aty;
      auto [t1, lo] = emit_expr(cg, c->args[1].get());
      auto [t2, hi] = emit_expr(cg, c->args[2].get());
      auto [t3, repl] = emit_expr(cg, c->args[3].get());
      (void)t1;
      (void)t2;
      (void)t3;
      std::string elem_ty;
      if (auto* nm = dynamic_cast<Name*>(c->args[0].get())) {
        auto it = cg.array_elem.find(nm->id);
        if (it != cg.array_elem.end() && !it->second.empty())
          elem_ty = it->second;
      }
      if (elem_ty.empty() && array_elem_ty_.count(repl) &&
          !array_elem_ty_[repl].empty()) {
        elem_ty = array_elem_ty_[repl];
        if (auto* nm = dynamic_cast<Name*>(c->args[0].get()))
          cg.array_elem[nm->id] = elem_ty;
      }
      if (elem_ty.empty())
        elem_ty = resolve_array_elem_ty(cg, c->args[0].get(), "");
      int esz = elem_byte_size(elem_ty);
      std::string r_slot = "%spm.rep." + std::to_string(cg.tmp++);
      hoist_alloca(cg, r_slot, "%Array");
      cg.lines.push_back("  store %Array " + repl + ", ptr " + r_slot);
      cg.lines.push_back("  call void @mylang_arr_splice_mut(ptr " + arr_ptr +
                         ", i32 " + lo + ", i32 " + hi + ", ptr " + r_slot +
                         ", i32 " + std::to_string(esz) + ")");
      return {"void", "0"};
    }
    if (qname == "str_bytes") {
      auto [sty, sval] = emit_expr(cg, c->args[0].get());
      (void)sty;
      std::string o_slot = "%sb.out." + std::to_string(cg.tmp++);
      hoist_alloca(cg, o_slot, "%Array");
      cg.lines.push_back("  call void @mylang_str_bytes(ptr " + sval +
                         ", ptr " + o_slot + ")");
      std::string res = cg.fresh();
      cg.lines.push_back("  " + res + " = load %Array, ptr " + o_slot);
      array_elem_ty_[res] = "i8";
      return {"%Array", res};
    }
    if (qname == "bytes_to_str") {
      auto [bty, bval] = emit_expr(cg, c->args[0].get());
      (void)bty;
      std::string b_slot = "%bs.in." + std::to_string(cg.tmp++);
      hoist_alloca(cg, b_slot, "%Array");
      cg.lines.push_back("  store %Array " + bval + ", ptr " + b_slot);
      std::string r = cg.fresh();
      cg.lines.push_back("  " + r + " = call ptr @mylang_bytes_to_str(ptr " +
                         b_slot + ")");
      return {"ptr", r};
    }
    if (qname == "str") {
      auto [aty, aval] = emit_expr(cg, c->args[0].get());
      if (aty == "ptr") return {"ptr", aval};
      if (aty == "double") {
        std::string buf = cg.fresh();
        cg.lines.push_back("  " + buf + " = call ptr @mylang_alloc(i64 64)");
        std::string fmt = cg.fresh();
        cg.lines.push_back(
            "  " + fmt +
            " = getelementptr inbounds i8, ptr @.fmt.float.g, i64 0");
        std::string ignore = cg.fresh();
        cg.lines.push_back("  " + ignore +
                           " = call i32 (ptr, i64, ptr, ...) @snprintf(ptr " +
                           buf + ", i64 64, ptr " + fmt + ", double " + aval +
                           ")");
        return {"ptr", buf};
      }
      if (aty == "i64") {
        std::string buf = cg.fresh();
        cg.lines.push_back("  " + buf + " = call ptr @mylang_alloc(i64 32)");
        std::string fmt = cg.fresh();
        const char* fmt_sym =
            is_signed_i64(aval) ? "@.fmt.i64.d" : "@.fmt.usize.d";
        cg.lines.push_back("  " + fmt + " = getelementptr inbounds i8, ptr " +
                           fmt_sym + ", i64 0");
        std::string ignore = cg.fresh();
        cg.lines.push_back("  " + ignore +
                           " = call i32 (ptr, i64, ptr, ...) @snprintf(ptr " +
                           buf + ", i64 32, ptr " + fmt + ", i64 " + aval +
                           ")");
        return {"ptr", buf};
      }
      std::string val = aval;
      if (aty == "i1" || aty == "i8") {
        val = cg.fresh();
        cg.lines.push_back("  " + val + " = zext " + aty + " " + aval +
                           " to i32");
        aty = "i32";
      }
      (void)aty;
      std::string buf = cg.fresh();
      cg.lines.push_back("  " + buf + " = call ptr @mylang_alloc(i64 32)");
      std::string fmt = cg.fresh();
      cg.lines.push_back(
          "  " + fmt +
          " = getelementptr inbounds i8, ptr @.fmt.digit, i64 0");
      std::string ignore = cg.fresh();
      cg.lines.push_back("  " + ignore +
                         " = call i32 (ptr, i64, ptr, ...) @snprintf(ptr " +
                         buf + ", i64 32, ptr " + fmt + ", i32 " + val + ")");
      return {"ptr", buf};
    }
    if (qname == "int") {
      auto [aty, aval] = emit_expr(cg, c->args[0].get());
      if (aty == "i32") return {"i32", aval};
      if (aty == "i8" || aty == "i1") {
        std::string z = cg.fresh();
        cg.lines.push_back("  " + z + " = zext " + aty + " " + aval +
                           " to i32");
        return {"i32", z};
      }
      if (aty == "i64") {
        std::string t = cg.fresh();
        cg.lines.push_back("  " + t + " = trunc i64 " + aval + " to i32");
        return {"i32", t};
      }
      if (aty == "double") {
        std::string t = cg.fresh();
        cg.lines.push_back("  " + t + " = fptosi double " + aval + " to i32");
        return {"i32", t};
      }
      std::string n = cg.fresh();
      cg.lines.push_back("  " + n + " = call i32 @atoi(ptr " + aval + ")");
      return {"i32", n};
    }
    if (qname == "i64") {
      auto [aty, aval] = emit_expr(cg, c->args[0].get());
      if (aty == "i64") {
        val_types_[aval] = Type::make(TypeKind::I64);
        return {"i64", aval};
      }
      std::string r = cg.fresh();
      if (aty == "i32")
        cg.lines.push_back("  " + r + " = sext i32 " + aval + " to i64");
      else if (aty == "i8" || aty == "i1")
        cg.lines.push_back("  " + r + " = zext " + aty + " " + aval + " to i64");
      else if (aty == "double")
        cg.lines.push_back("  " + r + " = fptosi double " + aval + " to i64");
      else
        cg.lines.push_back("  " + r + " = call i64 @strtoll(ptr " + aval +
                           ", ptr null, i32 10)");
      val_types_[r] = Type::make(TypeKind::I64);
      return {"i64", r};
    }
    if (qname == "float") {
      auto [aty, aval] = emit_expr(cg, c->args[0].get());
      if (aty == "double") return {"double", aval};
      std::string r = cg.fresh();
      if (aty == "i32")
        cg.lines.push_back("  " + r + " = sitofp i32 " + aval + " to double");
      else if (aty == "i8")
        cg.lines.push_back("  " + r + " = uitofp i8 " + aval + " to double");
      else if (aty == "i64")
        cg.lines.push_back("  " + r + " = " +
                           (is_signed_i64(aval) ? "sitofp" : "uitofp") +
                           " i64 " + aval + " to double");
      else
        cg.lines.push_back("  " + r + " = call double @strtod(ptr " + aval +
                           ", ptr null)");
      return {"double", r};
    }
    if (qname == "assert") {
      auto [cty, cval] = emit_expr(cg, c->args[0].get());
      (void)cty;
      std::string ok = cg.label("assert.ok");
      std::string bad = cg.label("assert.bad");
      cg.lines.push_back("  br i1 " + cval + ", label %" + ok + ", label %" +
                         bad);
      cg.lines.push_back(bad + ":");
      std::string msg = cg.fresh();
      cg.lines.push_back(
          "  " + msg +
          " = getelementptr inbounds i8, ptr @.msg.assert, i64 0");
      std::string fmt = cg.fresh();
      cg.lines.push_back("  " + fmt +
                         " = getelementptr inbounds i8, ptr @.fmt.str, i64 0");
      std::string ignore = cg.fresh();
      cg.lines.push_back("  " + ignore +
                         " = call i32 (ptr, ...) @printf(ptr " + fmt +
                         ", ptr " + msg + ")");
      cg.lines.push_back("  call void @exit(i32 1)");
      cg.lines.push_back("  unreachable");
      cg.lines.push_back(ok + ":");
      return {"void", "0"};
    }
    auto it = sigs_.find(qname);
    if (it == sigs_.end() && !mod_prefix.empty()) {
      it = sigs_.find(mod_prefix + qname);
      if (it != sigs_.end()) qname = mod_prefix + qname;
    }
    if (it == sigs_.end()) {
      if (auto* fg = dynamic_cast<FieldGet*>(c->func.get()))
        return emit_method_call(cg, fg, c->args);
      throw std::runtime_error("unknown function " + qname);
    }
    const TypePtr& fty = it->second;
    const bool is_dyn = fty->is_dyn;
    const bool is_extern = is_dyn || abi_syms_.count(qname) != 0;
    std::string call_target = llvm_link_name(qname);
    size_t arg_start = 0;
    if (is_dyn) {
      auto [fpty, fp] = emit_expr(cg, c->args[0].get());
      (void)fpty;
      emit_ffie_null_check(cg, fp, qname);
      call_target = fp;
      arg_start = 1;
    }
    std::ostringstream args;
    for (size_t i = arg_start; i < c->args.size(); ++i) {
      if (i > arg_start) args << ", ";
      if (!is_extern && i < fty->param_mut.size() && fty->param_mut[i]) {
        auto [lty, lptr] = emit_lvalue_ptr(cg, c->args[i].get());
        (void)lty;
        args << "ptr " << lptr;
        continue;
      }
      auto [ty, v] = emit_expr(cg, c->args[i].get());
      if (is_extern) {
        if (i < fty->params.size()) {
          const TypePtr& pt = fty->params[i];
          std::string aty = llvm_ffi_type(pt);
          if (pt->kind == TypeKind::Bool && ty == "i1") {
            std::string z = cg.fresh();
            cg.lines.push_back("  " + z + " = zext i1 " + v + " to i32");
            v = z;
          } else if (pt->kind == TypeKind::Float && ty == "i32") {
            std::string f = cg.fresh();
            cg.lines.push_back("  " + f + " = sitofp i32 " + v + " to double");
            v = f;
          } else if (pt->kind == TypeKind::Usize && ty == "i32") {
            std::string z = cg.fresh();
            cg.lines.push_back("  " + z + " = zext i32 " + v + " to i64");
            v = z;
          } else if (pt->kind == TypeKind::I64 && ty == "i32") {
            std::string s = cg.fresh();
            cg.lines.push_back("  " + s + " = sext i32 " + v + " to i64");
            v = s;
          } else if (pt->kind == TypeKind::U8 && ty == "i32") {
            std::string t = cg.fresh();
            cg.lines.push_back("  " + t + " = trunc i32 " + v + " to i8");
            v = t;
          }
          args << aty << " " << v;
        } else {
          // Variadic C default argument promotion
          if (ty == "i1" || ty == "i8") {
            std::string z = cg.fresh();
            cg.lines.push_back("  " + z + " = zext " + ty + " " + v +
                               " to i32");
            ty = "i32";
            v = z;
          }
          args << ty << " " << v;
        }
      } else {
        const TypePtr& pt = fty->params[i];
        if (pt->kind == TypeKind::Usize && ty == "i32") {
          std::string z = cg.fresh();
          cg.lines.push_back("  " + z + " = zext i32 " + v + " to i64");
          ty = "i64";
          v = z;
        } else if (pt->kind == TypeKind::I64 && ty == "i32") {
          std::string s = cg.fresh();
          cg.lines.push_back("  " + s + " = sext i32 " + v + " to i64");
          ty = "i64";
          v = s;
        } else if (pt->kind == TypeKind::U8 && ty == "i32") {
          std::string t = cg.fresh();
          cg.lines.push_back("  " + t + " = trunc i32 " + v + " to i8");
          ty = "i8";
          v = t;
        }
        args << ty << " " << v;
      }
      if (ty == "%Array") {
        // propagate elem type if known
      }
    }
    std::string llvm_ret =
        is_extern ? llvm_ffi_type(fty->ret) : llvm_type(fty->ret);
    std::string my_ret = llvm_type(fty->ret);
    std::string call_sig = llvm_ret;
    if (is_extern && fty->is_variadic) {
      std::ostringstream vs;
      vs << llvm_ret << " (";
      for (size_t i = arg_start; i < fty->params.size(); ++i) {
        if (i > arg_start) vs << ", ";
        vs << llvm_ffi_type(fty->params[i]);
      }
      vs << ", ...)";
      call_sig = vs.str();
    }
    if (llvm_ret == "void") {
      cg.lines.push_back("  call " + call_sig + " " + call_target + "(" +
                         args.str() + ")");
      return {"void", "0"};
    }
    std::string r = cg.fresh();
    cg.lines.push_back("  " + r + " = call " + call_sig + " " + call_target +
                       "(" + args.str() + ")");
    if (is_extern && fty->ret->kind == TypeKind::Bool && llvm_ret == "i32") {
      std::string b = cg.fresh();
      cg.lines.push_back("  " + b + " = icmp ne i32 " + r + ", 0");
      return {"i1", b};
    }
    if (fty->ret->kind == TypeKind::Array)
      array_elem_ty_[r] = llvm_type(fty->ret->elem);
    if (fty->ret->kind == TypeKind::Map || fty->ret->kind == TypeKind::I64 ||
        fty->ret->kind == TypeKind::Enum || fty->ret->kind == TypeKind::Func ||
        fty->ret->kind == TypeKind::Array)
      val_types_[r] = fty->ret;
    return {my_ret, r};
  }
};

}  // namespace

std::string emit_llir(const TypedProgram& typed, bool debug_trace) {
  return ModuleGen(typed, debug_trace).emit();
}