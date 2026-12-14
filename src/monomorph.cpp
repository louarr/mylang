#include "monomorph.hpp"

#include <deque>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

#include "diag.hpp"

namespace {

using SubstMap = std::unordered_map<std::string, const TypeAnn*>;

TypeAnnPtr clone_type_ann(const TypeAnn* a, const SubstMap& subst) {
  if (!a) return nullptr;
  if (!a->elem && !a->key && !a->is_func && a->type_args.empty()) {
    auto it = subst.find(a->name);
    if (it != subst.end()) {
      SubstMap empty;
      return clone_type_ann(it->second, empty);
    }
  }
  auto out = std::make_unique<TypeAnn>();
  out->name = a->name;
  for (const auto& arg : a->type_args)
    out->type_args.push_back(clone_type_ann(arg.get(), subst));
  out->elem = clone_type_ann(a->elem.get(), subst);
  out->key = clone_type_ann(a->key.get(), subst);
  out->val = clone_type_ann(a->val.get(), subst);
  out->is_func = a->is_func;
  for (const auto& fp : a->fn_params)
    out->fn_params.push_back(clone_type_ann(fp.get(), subst));
  out->fn_ret = clone_type_ann(a->fn_ret.get(), subst);
  return out;
}

bool extract_dotted_path(const Expr* e, std::string& out) {
  if (auto* nm = dynamic_cast<const Name*>(e)) {
    out = nm->id;
    return true;
  }
  if (auto* fg = dynamic_cast<const FieldGet*>(e)) {
    std::string lhs;
    if (!extract_dotted_path(fg->base.get(), lhs)) return false;
    out = lhs + "." + fg->field;
    return true;
  }
  return false;
}

ExprPtr make_dotted_expr(const std::string& path, int line) {
  auto dot = path.find('.');
  if (dot == std::string::npos) {
    auto nm = std::make_unique<Name>();
    nm->line = line;
    nm->id = path;
    return nm;
  }
  auto base = std::make_unique<Name>();
  base->line = line;
  base->id = path.substr(0, dot);
  ExprPtr cur = std::move(base);
  size_t pos = dot + 1;
  while (pos < path.size()) {
    auto nxt = path.find('.', pos);
    std::string seg =
        (nxt == std::string::npos) ? path.substr(pos) : path.substr(pos, nxt - pos);
    auto fg = std::make_unique<FieldGet>();
    fg->line = line;
    fg->base = std::move(cur);
    fg->field = seg;
    cur = std::move(fg);
    if (nxt == std::string::npos) break;
    pos = nxt + 1;
  }
  return cur;
}

std::string sanitize_mangle_part(const std::string& s) {
  std::string r;
  r.reserve(s.size());
  for (char ch : s) r.push_back(ch == '.' ? '_' : ch);
  return r;
}

std::string mangle_type_ann(const TypeAnn& a) {
  if (a.is_func) {
    std::string r = "Fn";
    for (const auto& fp : a.fn_params) r += "_" + mangle_type_ann(*fp);
    r += "__" + (a.fn_ret ? mangle_type_ann(*a.fn_ret) : std::string("void"));
    return r;
  }
  if (a.elem) return "Arr_" + mangle_type_ann(*a.elem);
  if (a.key && a.val)
    return "Map_" + mangle_type_ann(*a.key) + "_" + mangle_type_ann(*a.val);
  std::string base = sanitize_mangle_part(a.name);
  for (const auto& arg : a.type_args) base += "__" + mangle_type_ann(*arg);
  return base;
}

std::string mangle_inst(const std::string& template_name,
                        const std::vector<TypeAnnPtr>& args) {
  // Preserve any leading module prefix ("mod.Result" -> "mod.Result__int__str")
  std::string out = template_name;
  for (const auto& arg : args) out += "__" + mangle_type_ann(*arg);
  return out;
}

class Monomorphizer {
 public:
  explicit Monomorphizer(Program& prog) : prog_(prog) {}

  void run() {
    for (const auto& id : prog_.interfaces) interfaces_[id.name] = &id;

    std::vector<StructDef> concrete_structs;
    std::vector<EnumDef> concrete_enums;
    std::vector<FunctionDef> concrete_funcs;

    for (auto& s : prog_.structs) {
      if (!s.type_params.empty()) {
        std::string n = s.name;
        generic_structs_[n] = std::move(s);
      } else {
        concrete_structs.push_back(std::move(s));
      }
    }
    for (auto& e : prog_.enums) {
      if (!e.type_params.empty()) {
        std::string n = e.name;
        generic_enums_[n] = std::move(e);
      } else {
        concrete_enums.push_back(std::move(e));
      }
    }
    for (auto& f : prog_.funcs) {
      bool is_generic_method =
          !f.recv_type.empty() &&
          (generic_structs_.count(f.recv_type) || generic_enums_.count(f.recv_type));
      if (is_generic_method) {
        generic_methods_[f.recv_type].push_back(std::move(f));
      } else if (!f.type_params.empty()) {
        std::string n = f.name;
        generic_funcs_[n] = std::move(f);
      } else {
        concrete_funcs.push_back(std::move(f));
      }
    }

    for (const auto& ic : prog_.impl_checks) {
      if (ic.type_params.empty() && !generic_structs_.count(ic.target_type) &&
          !generic_enums_.count(ic.target_type)) {
        BoundCheck bc;
        bc.concrete = std::make_unique<TypeAnn>();
        bc.concrete->name = ic.target_type;
        bc.iface_name = ic.iface_name;
        bc.def_mod = mod_prefix_of_name(ic.target_type);
        bc.tmpl_name = "impl " + ic.iface_name + " for " + ic.target_type;
        bc.tparam_name = ic.target_type;
        bc.line = ic.line;
        bound_checks_.push_back(std::move(bc));
      } else {
        generic_impl_checks_[ic.target_type].push_back(ic);
      }
    }

    if (generic_structs_.empty() && generic_enums_.empty() &&
        generic_funcs_.empty()) {
      prog_.structs = std::move(concrete_structs);
      prog_.enums = std::move(concrete_enums);
      prog_.funcs = std::move(concrete_funcs);
      verify_interface_bounds();
      return;
    }

    prog_.structs = std::move(concrete_structs);
    prog_.enums = std::move(concrete_enums);
    prog_.funcs = std::move(concrete_funcs);

    // Rewrite initial concrete definitions (which may enqueue instantiations)
    for (auto& s : prog_.structs) rewrite_struct(s);
    for (auto& e : prog_.enums) rewrite_enum(e);
    for (auto& c : prog_.consts) {
      cur_mod_ = mod_prefix_of_name(c.name);
      if (c.ann) rewrite_type_ann(c.ann.get(), c.line);
      rewrite_expr(c.value);
    }
    for (auto& f : prog_.funcs) rewrite_func(f);

    // Drain worklist (handles transitive generic instantiations)
    size_t processed = 0;
    while (!pending_structs_.empty() || !pending_enums_.empty() ||
           !pending_funcs_.empty()) {
      if (++processed > 2000)
        diag::fail(0, 0, "generic instantiation limit exceeded (recursive generic?)");

      while (!pending_structs_.empty()) {
        StructDef sd = std::move(pending_structs_.front());
        pending_structs_.pop_front();
        rewrite_struct(sd);
        prog_.structs.push_back(std::move(sd));
      }
      while (!pending_enums_.empty()) {
        EnumDef ed = std::move(pending_enums_.front());
        pending_enums_.pop_front();
        rewrite_enum(ed);
        prog_.enums.push_back(std::move(ed));
      }
      while (!pending_funcs_.empty()) {
        FunctionDef fd = std::move(pending_funcs_.front());
        pending_funcs_.pop_front();
        rewrite_func(fd);
        prog_.funcs.push_back(std::move(fd));
      }
    }
    verify_interface_bounds();
  }

 private:
  struct BoundCheck {
    TypeAnnPtr concrete;
    std::string iface_name;
    std::string def_mod;
    std::string tmpl_name;
    std::string tparam_name;
    int line = 0;
  };

  Program& prog_;
  std::unordered_map<std::string, const InterfaceDef*> interfaces_;
  std::vector<BoundCheck> bound_checks_;
  std::unordered_map<std::string, std::vector<ImplCheck>> generic_impl_checks_;
  std::unordered_map<std::string, StructDef> generic_structs_;
  std::unordered_map<std::string, EnumDef> generic_enums_;
  std::unordered_map<std::string, FunctionDef> generic_funcs_;
  std::unordered_map<std::string, std::vector<FunctionDef>> generic_methods_;

  std::unordered_set<std::string> inst_structs_;
  std::unordered_set<std::string> inst_enums_;
  std::unordered_set<std::string> inst_funcs_;

  std::deque<StructDef> pending_structs_;
  std::deque<EnumDef> pending_enums_;
  std::deque<FunctionDef> pending_funcs_;

  std::string cur_mod_;

  std::string mod_prefix_of_name(const std::string& name) const {
    auto dot = name.find('.');
    if (dot == std::string::npos) return {};
    std::string head = name.substr(0, dot);
    if (generic_structs_.count(head) || generic_enums_.count(head)) return {};
    for (const auto& s : prog_.structs)
      if (s.name == head) return {};
    for (const auto& e : prog_.enums)
      if (e.name == head) return {};
    if (inst_structs_.count(head) || inst_enums_.count(head)) return {};
    return head + ".";
  }

  bool is_generic_template(const std::string& name, std::string& resolved) const {
    if (generic_structs_.count(name) || generic_enums_.count(name) ||
        generic_funcs_.count(name)) {
      resolved = name;
      return true;
    }
    if (!cur_mod_.empty()) {
      std::string q = cur_mod_ + name;
      if (generic_structs_.count(q) || generic_enums_.count(q) ||
          generic_funcs_.count(q)) {
        resolved = q;
        return true;
      }
    }
    return false;
  }

  ExprPtr clone_expr(const Expr* e, const SubstMap& subst) const {
    if (!e) return nullptr;
    if (auto* n = dynamic_cast<const IntLit*>(e)) {
      auto r = std::make_unique<IntLit>(*n);
      return r;
    }
    if (auto* n = dynamic_cast<const FloatLit*>(e)) {
      auto r = std::make_unique<FloatLit>(*n);
      return r;
    }
    if (auto* n = dynamic_cast<const BoolLit*>(e)) {
      auto r = std::make_unique<BoolLit>(*n);
      return r;
    }
    if (auto* n = dynamic_cast<const StringLit*>(e)) {
      auto r = std::make_unique<StringLit>(*n);
      return r;
    }
    if (auto* n = dynamic_cast<const Name*>(e)) {
      auto r = std::make_unique<Name>();
      r->line = n->line;
      r->id = n->id;
      return r;
    }
    if (auto* u = dynamic_cast<const UnaryOp*>(e)) {
      auto r = std::make_unique<UnaryOp>();
      r->line = u->line;
      r->op = u->op;
      r->operand = clone_expr(u->operand.get(), subst);
      return r;
    }
    if (auto* b = dynamic_cast<const BinOp*>(e)) {
      auto r = std::make_unique<BinOp>();
      r->line = b->line;
      r->op = b->op;
      r->left = clone_expr(b->left.get(), subst);
      r->right = clone_expr(b->right.get(), subst);
      return r;
    }
    if (auto* c = dynamic_cast<const Call*>(e)) {
      auto r = std::make_unique<Call>();
      r->line = c->line;
      r->func = clone_expr(c->func.get(), subst);
      for (const auto& a : c->args) r->args.push_back(clone_expr(a.get(), subst));
      r->arg_names = c->arg_names;
      return r;
    }
    if (auto* gi = dynamic_cast<const GenericInst*>(e)) {
      auto r = std::make_unique<GenericInst>();
      r->line = gi->line;
      r->base = clone_expr(gi->base.get(), subst);
      for (const auto& ta : gi->type_args)
        r->type_args.push_back(clone_type_ann(ta.get(), subst));
      return r;
    }
    if (auto* ix = dynamic_cast<const Index*>(e)) {
      // If base is a generic template and index is a type param name (e.g.,
      // Option[T].Some), promote to GenericInst with substituted TypeAnn.
      std::string bpath, resolved, apath;
      if (extract_dotted_path(ix->base.get(), bpath) &&
          is_generic_template(bpath, resolved) &&
          extract_dotted_path(ix->index.get(), apath)) {
        auto ta = std::make_unique<TypeAnn>();
        ta->name = apath;
        auto r = std::make_unique<GenericInst>();
        r->line = ix->line;
        r->base = clone_expr(ix->base.get(), subst);
        r->type_args.push_back(clone_type_ann(ta.get(), subst));
        return r;
      }
      auto r = std::make_unique<Index>();
      r->line = ix->line;
      r->base = clone_expr(ix->base.get(), subst);
      r->index = clone_expr(ix->index.get(), subst);
      return r;
    }
    if (auto* sl = dynamic_cast<const Slice*>(e)) {
      auto r = std::make_unique<Slice>();
      r->line = sl->line;
      r->base = clone_expr(sl->base.get(), subst);
      r->start = clone_expr(sl->start.get(), subst);
      r->end_excl = clone_expr(sl->end_excl.get(), subst);
      return r;
    }
    if (auto* fg = dynamic_cast<const FieldGet*>(e)) {
      auto r = std::make_unique<FieldGet>();
      r->line = fg->line;
      r->base = clone_expr(fg->base.get(), subst);
      r->field = fg->field;
      return r;
    }
    if (auto* tr = dynamic_cast<const TryExpr*>(e)) {
      auto r = std::make_unique<TryExpr>();
      r->line = tr->line;
      r->operand = clone_expr(tr->operand.get(), subst);
      return r;
    }
    if (auto* al = dynamic_cast<const ArrayLit*>(e)) {
      auto r = std::make_unique<ArrayLit>();
      r->line = al->line;
      for (const auto& el : al->elems)
        r->elems.push_back(clone_expr(el.get(), subst));
      return r;
    }
    if (auto* dl = dynamic_cast<const DictLit*>(e)) {
      auto r = std::make_unique<DictLit>();
      r->line = dl->line;
      for (const auto& [k, v] : dl->entries)
        r->entries.emplace_back(clone_expr(k.get(), subst),
                                clone_expr(v.get(), subst));
      return r;
    }
    if (auto* lam = dynamic_cast<const Lambda*>(e)) {
      auto r = std::make_unique<Lambda>();
      r->line = lam->line;
      for (const auto& p : lam->params)
        r->params.push_back({p.name, clone_type_ann(p.ann.get(), subst), nullptr});
      r->ret_ann = clone_type_ann(lam->ret_ann.get(), subst);
      for (const auto& st : lam->body)
        r->body.push_back(clone_stmt(st.get(), subst));
      return r;
    }
    if (auto* rg = dynamic_cast<const Range*>(e)) {
      auto r = std::make_unique<Range>();
      r->line = rg->line;
      r->start = clone_expr(rg->start.get(), subst);
      r->end_excl = clone_expr(rg->end_excl.get(), subst);
      return r;
    }
    throw std::runtime_error("unsupported expr in monomorphizer clone");
  }

  StmtPtr clone_stmt(const Stmt* s, const SubstMap& subst) const {
    if (!s) return nullptr;
    if (auto* es = dynamic_cast<const ExprStmt*>(s)) {
      auto r = std::make_unique<ExprStmt>();
      r->line = es->line;
      r->expr = clone_expr(es->expr.get(), subst);
      return r;
    }
    if (auto* l = dynamic_cast<const Let*>(s)) {
      auto r = std::make_unique<Let>();
      r->line = l->line;
      r->name = l->name;
      r->ann = clone_type_ann(l->ann.get(), subst);
      r->value = clone_expr(l->value.get(), subst);
      return r;
    }
    if (auto* a = dynamic_cast<const Assign*>(s)) {
      auto r = std::make_unique<Assign>();
      r->line = a->line;
      r->name = a->name;
      r->value = clone_expr(a->value.get(), subst);
      return r;
    }
    if (auto* a = dynamic_cast<const IndexAssign*>(s)) {
      auto r = std::make_unique<IndexAssign>();
      r->line = a->line;
      r->base = clone_expr(a->base.get(), subst);
      r->index = clone_expr(a->index.get(), subst);
      r->value = clone_expr(a->value.get(), subst);
      return r;
    }
    if (auto* a = dynamic_cast<const FieldAssign*>(s)) {
      auto r = std::make_unique<FieldAssign>();
      r->line = a->line;
      r->base = clone_expr(a->base.get(), subst);
      r->field = a->field;
      r->value = clone_expr(a->value.get(), subst);
      return r;
    }
    if (auto* a = dynamic_cast<const AugAssign*>(s)) {
      auto r = std::make_unique<AugAssign>();
      r->line = a->line;
      r->name = a->name;
      r->op = a->op;
      r->value = clone_expr(a->value.get(), subst);
      return r;
    }
    if (auto* rt = dynamic_cast<const Return*>(s)) {
      auto r = std::make_unique<Return>();
      r->line = rt->line;
      r->value = clone_expr(rt->value.get(), subst);
      return r;
    }
    if (dynamic_cast<const Pass*>(s)) {
      auto r = std::make_unique<Pass>();
      r->line = s->line;
      return r;
    }
    if (dynamic_cast<const Break*>(s)) {
      auto r = std::make_unique<Break>();
      r->line = s->line;
      return r;
    }
    if (dynamic_cast<const Continue*>(s)) {
      auto r = std::make_unique<Continue>();
      r->line = s->line;
      return r;
    }
    if (auto* d = dynamic_cast<const Defer*>(s)) {
      auto r = std::make_unique<Defer>();
      r->line = d->line;
      r->stmt = clone_stmt(d->stmt.get(), subst);
      return r;
    }
    if (auto* i = dynamic_cast<const If*>(s)) {
      auto r = std::make_unique<If>();
      r->line = i->line;
      r->cond = clone_expr(i->cond.get(), subst);
      for (const auto& st : i->then_body)
        r->then_body.push_back(clone_stmt(st.get(), subst));
      for (const auto& [ec, eb] : i->elifs) {
        std::vector<StmtPtr> body;
        for (const auto& st : eb) body.push_back(clone_stmt(st.get(), subst));
        r->elifs.emplace_back(clone_expr(ec.get(), subst), std::move(body));
      }
      for (const auto& st : i->else_body)
        r->else_body.push_back(clone_stmt(st.get(), subst));
      r->has_else = i->has_else;
      return r;
    }
    if (auto* w = dynamic_cast<const While*>(s)) {
      auto r = std::make_unique<While>();
      r->line = w->line;
      r->cond = clone_expr(w->cond.get(), subst);
      for (const auto& st : w->body)
        r->body.push_back(clone_stmt(st.get(), subst));
      return r;
    }
    if (auto* f = dynamic_cast<const For*>(s)) {
      auto r = std::make_unique<For>();
      r->line = f->line;
      r->var = f->var;
      r->iterable = clone_expr(f->iterable.get(), subst);
      for (const auto& st : f->body)
        r->body.push_back(clone_stmt(st.get(), subst));
      return r;
    }
    if (auto* m = dynamic_cast<const Match*>(s)) {
      auto r = std::make_unique<Match>();
      r->line = m->line;
      r->scrutinee = clone_expr(m->scrutinee.get(), subst);
      for (const auto& arm : m->arms) {
        MatchArm na;
        na.line = arm.line;
        na.pat.kind = arm.pat.kind;
        na.pat.line = arm.pat.line;
        na.pat.int_val = arm.pat.int_val;
        na.pat.bool_val = arm.pat.bool_val;
        na.pat.str_val = arm.pat.str_val;
        na.pat.enum_name = arm.pat.enum_name;
        for (const auto& ta : arm.pat.enum_type_args)
          na.pat.enum_type_args.push_back(clone_type_ann(ta.get(), subst));
        na.pat.variant_name = arm.pat.variant_name;
        na.pat.bindings = arm.pat.bindings;
        for (const auto& st : arm.body)
          na.body.push_back(clone_stmt(st.get(), subst));
        r->arms.push_back(std::move(na));
      }
      return r;
    }
    throw std::runtime_error("unsupported stmt in monomorphizer clone");
  }

  void instantiate_methods_for(const std::string& tmpl_name,
                               const std::string& mangled_recv,
                               const std::vector<std::string>& type_params,
                               const std::vector<TypeAnnPtr>& args) {
    auto icit = generic_impl_checks_.find(tmpl_name);
    if (icit != generic_impl_checks_.end()) {
      for (const auto& ic : icit->second) {
        BoundCheck bc;
        bc.concrete = std::make_unique<TypeAnn>();
        bc.concrete->name = mangled_recv;
        bc.iface_name = ic.iface_name;
        bc.def_mod = mod_prefix_of_name(ic.target_type);
        bc.tmpl_name = "impl " + ic.iface_name + " for " + ic.target_type;
        bc.tparam_name = mangled_recv;
        bc.line = ic.line;
        bound_checks_.push_back(std::move(bc));
      }
    }
    auto mit = generic_methods_.find(tmpl_name);
    if (mit == generic_methods_.end()) return;
    for (const auto& m : mit->second) {
      SubstMap subst;
      const auto& tps = !m.type_params.empty() ? m.type_params : type_params;
      if (tps.size() != args.size())
        diag::fail(m.line, 0,
                   "method '" + m.name + "' type parameter count does not match '" +
                       tmpl_name + "'");
      record_bound_checks(m.name, tps, m.type_bounds, args, m.line);
      for (size_t i = 0; i < tps.size(); ++i) subst[tps[i]] = args[i].get();

      std::string suffix = m.name.substr(tmpl_name.size());  // ".method"
      std::string mname = mangled_recv + suffix;
      if (!inst_funcs_.insert(mname).second) continue;

      FunctionDef nf;
      nf.name = mname;
      nf.recv_type = mangled_recv;
      nf.line = m.line;
      nf.source_file = m.source_file;
      for (const auto& p : m.params) {
        ParamDef np;
        np.name = p.name;
        np.is_mut = p.is_mut;
        np.ann = clone_type_ann(p.ann.get(), subst);
        if (p.default_val) np.default_val = clone_expr(p.default_val.get(), subst);
        nf.params.push_back(std::move(np));
      }
      nf.ret_ann = clone_type_ann(m.ret_ann.get(), subst);
      for (const auto& st : m.body)
        nf.body.push_back(clone_stmt(st.get(), subst));
      pending_funcs_.push_back(std::move(nf));
    }
  }

  std::string instantiate_struct(const std::string& tmpl_name,
                                 const std::vector<TypeAnnPtr>& args,
                                 int line) {
    const StructDef& tmpl = generic_structs_.at(tmpl_name);
    if (args.size() != tmpl.type_params.size())
      diag::fail(line, 0,
                 "generic struct '" + tmpl_name + "' expects " +
                     std::to_string(tmpl.type_params.size()) +
                     " type argument(s), got " + std::to_string(args.size()));
    record_bound_checks(tmpl_name, tmpl.type_params, tmpl.type_bounds, args,
                        line);
    std::string mangled = mangle_inst(tmpl_name, args);
    if (inst_structs_.insert(mangled).second) {
      SubstMap subst;
      for (size_t i = 0; i < tmpl.type_params.size(); ++i)
        subst[tmpl.type_params[i]] = args[i].get();
      StructDef ns;
      ns.name = mangled;
      ns.line = tmpl.line;
      ns.source_file = tmpl.source_file;
      for (const auto& fd : tmpl.fields) {
        FieldDef nfd;
        nfd.name = fd.name;
        nfd.ann = clone_type_ann(fd.ann.get(), subst);
        if (fd.default_val) nfd.default_val = clone_expr(fd.default_val.get(), subst);
        ns.fields.push_back(std::move(nfd));
      }
      pending_structs_.push_back(std::move(ns));
      instantiate_methods_for(tmpl_name, mangled, tmpl.type_params, args);
    }
    return mangled;
  }

  static std::string type_ann_readable(const TypeAnn* a,
                                       const std::string& self_name = "") {
    if (!a) return "void";
    if (a->is_func) {
      std::string s = "fn(";
      for (size_t i = 0; i < a->fn_params.size(); ++i) {
        if (i) s += ", ";
        s += type_ann_readable(a->fn_params[i].get(), self_name);
      }
      s += ")";
      if (a->fn_ret) s += " -> " + type_ann_readable(a->fn_ret.get(), self_name);
      return s;
    }
    if (a->elem) return "[" + type_ann_readable(a->elem.get(), self_name) + "]";
    if (a->key && a->val)
      return "{" + type_ann_readable(a->key.get(), self_name) + ": " +
             type_ann_readable(a->val.get(), self_name) + "}";
    std::string nm = (a->name == "Self" && !self_name.empty()) ? self_name : a->name;
    if (!a->type_args.empty()) {
      nm += "[";
      for (size_t i = 0; i < a->type_args.size(); ++i) {
        if (i) nm += ", ";
        nm += type_ann_readable(a->type_args[i].get(), self_name);
      }
      nm += "]";
    }
    return nm;
  }

  void record_bound_checks(
      const std::string& tmpl_name,
      const std::vector<std::string>& type_params,
      const std::vector<std::vector<std::string>>& type_bounds,
      const std::vector<TypeAnnPtr>& args, int line) {
    if (type_bounds.empty()) return;
    std::string dm = mod_prefix_of_name(tmpl_name);
    SubstMap empty;
    for (size_t i = 0; i < type_params.size() && i < type_bounds.size(); ++i) {
      for (const auto& bname : type_bounds[i]) {
        BoundCheck bc;
        bc.concrete = clone_type_ann(args[i].get(), empty);
        bc.iface_name = bname;
        bc.def_mod = dm;
        bc.tmpl_name = tmpl_name;
        bc.tparam_name = type_params[i];
        bc.line = line;
        bound_checks_.push_back(std::move(bc));
      }
    }
  }

  static bool builtin_satisfies_method(const TypeAnn* concrete,
                                       const InterfaceMethodSig& req) {
    if (!concrete) return false;
    std::string ret_s = type_ann_readable(req.ret_ann.get());
    if (concrete->elem) {
      if ((req.name == "len" || req.name == "cap") && req.params.size() == 1 &&
          (ret_s == "int" || !req.ret_ann))
        return true;
      if ((req.name == "clear" || req.name == "free") && req.params.size() == 1 &&
          (ret_s == "void" || !req.ret_ann))
        return true;
      if (req.name == "push" && req.params.size() == 2) return true;
      if (req.name == "pop" && req.params.size() == 1) return true;
    } else if (concrete->key && concrete->val) {
      if (req.name == "len" && req.params.size() == 1 &&
          (ret_s == "int" || !req.ret_ann))
        return true;
      if ((req.name == "clear" || req.name == "free") && req.params.size() == 1 &&
          (ret_s == "void" || !req.ret_ann))
        return true;
    } else if (!concrete->is_func && concrete->name == "str") {
      if (req.name == "len" && req.params.size() == 1 &&
          (ret_s == "int" || !req.ret_ann))
        return true;
    }
    return false;
  }

  void verify_interface_bounds() const {
    if (bound_checks_.empty()) return;
    std::unordered_map<std::string, const FunctionDef*> fn_map;
    for (const auto& f : prog_.funcs) fn_map[f.name] = &f;

    for (const auto& bc : bound_checks_) {
      const InterfaceDef* iface = nullptr;
      auto it = interfaces_.find(bc.iface_name);
      if (it != interfaces_.end()) {
        iface = it->second;
      } else if (!bc.def_mod.empty()) {
        auto it2 = interfaces_.find(bc.def_mod + bc.iface_name);
        if (it2 != interfaces_.end()) iface = it2->second;
      }
      if (!iface) {
        diag::fail(bc.line, 0,
                   "unknown interface '" + bc.iface_name + "' in bound on '" +
                       bc.tmpl_name + "'");
      }
      std::string cname = type_ann_readable(bc.concrete.get());
      for (const auto& req : iface->methods) {
        if (builtin_satisfies_method(bc.concrete.get(), req)) continue;
        std::string mkey =
            (!bc.concrete->elem && !bc.concrete->key && !bc.concrete->is_func)
                ? (bc.concrete->name + "." + req.name)
                : "";
        auto fit = mkey.empty() ? fn_map.end() : fn_map.find(mkey);
        if (fit == fn_map.end()) {
          diag::fail(bc.line, 0,
                     "type '" + cname + "' does not satisfy interface '" +
                         bc.iface_name + "': missing method '" + req.name +
                         "'");
        }
        const FunctionDef* impl = fit->second;
        if (impl->params.size() != req.params.size()) {
          diag::fail(bc.line, 0,
                     "type '" + cname + "' does not satisfy interface '" +
                         bc.iface_name + "': method '" + req.name + "' has " +
                         std::to_string(impl->params.size()) +
                         " parameter(s), expected " +
                         std::to_string(req.params.size()));
        }
        for (size_t k = 0; k < req.params.size(); ++k) {
          if (impl->params[k].is_mut != req.params[k].is_mut) {
            diag::fail(bc.line, 0,
                       "type '" + cname + "' does not satisfy interface '" +
                           bc.iface_name + "': method '" + req.name +
                           "' parameter '" + impl->params[k].name +
                           "' mutability mismatch");
          }
          if (k > 0 && req.params[k].ann && impl->params[k].ann) {
            std::string want_p =
                type_ann_readable(req.params[k].ann.get(), bc.concrete->name);
            std::string got_p = type_ann_readable(impl->params[k].ann.get());
            if (want_p != got_p) {
              diag::fail(bc.line, 0,
                         "type '" + cname + "' does not satisfy interface '" +
                             bc.iface_name + "': method '" + req.name +
                             "' parameter '" + impl->params[k].name +
                             "' has type '" + got_p + "', expected '" +
                             want_p + "'");
            }
          }
        }
        if (req.ret_ann) {
          std::string want_r =
              type_ann_readable(req.ret_ann.get(), bc.concrete->name);
          std::string got_r = type_ann_readable(impl->ret_ann.get());
          if (want_r != got_r) {
            diag::fail(bc.line, 0,
                       "type '" + cname + "' does not satisfy interface '" +
                           bc.iface_name + "': method '" + req.name +
                           "' returns '" + got_r + "', expected '" + want_r +
                           "'");
          }
        }
      }
    }
  }

  std::string instantiate_enum(const std::string& tmpl_name,
                               const std::vector<TypeAnnPtr>& args, int line) {
    const EnumDef& tmpl = generic_enums_.at(tmpl_name);
    if (args.size() != tmpl.type_params.size())
      diag::fail(line, 0,
                 "generic enum '" + tmpl_name + "' expects " +
                     std::to_string(tmpl.type_params.size()) +
                     " type argument(s), got " + std::to_string(args.size()));
    record_bound_checks(tmpl_name, tmpl.type_params, tmpl.type_bounds, args,
                        line);
    std::string mangled = mangle_inst(tmpl_name, args);
    if (inst_enums_.insert(mangled).second) {
      SubstMap subst;
      for (size_t i = 0; i < tmpl.type_params.size(); ++i)
        subst[tmpl.type_params[i]] = args[i].get();
      EnumDef ne;
      ne.name = mangled;
      ne.line = tmpl.line;
      ne.source_file = tmpl.source_file;
      for (const auto& vd : tmpl.variants) {
        VariantDef nvd;
        nvd.name = vd.name;
        nvd.line = vd.line;
        for (const auto& f : vd.fields)
          nvd.fields.push_back(clone_type_ann(f.get(), subst));
        ne.variants.push_back(std::move(nvd));
      }
      pending_enums_.push_back(std::move(ne));
      instantiate_methods_for(tmpl_name, mangled, tmpl.type_params, args);
    }
    return mangled;
  }

  std::string instantiate_func(const std::string& tmpl_name,
                               const std::vector<TypeAnnPtr>& args, int line) {
    const FunctionDef& tmpl = generic_funcs_.at(tmpl_name);
    if (args.size() != tmpl.type_params.size())
      diag::fail(line, 0,
                 "generic function '" + tmpl_name + "' expects " +
                     std::to_string(tmpl.type_params.size()) +
                     " type argument(s), got " + std::to_string(args.size()));
    record_bound_checks(tmpl_name, tmpl.type_params, tmpl.type_bounds, args,
                        line);
    std::string mangled = mangle_inst(tmpl_name, args);
    if (inst_funcs_.insert(mangled).second) {
      SubstMap subst;
      for (size_t i = 0; i < tmpl.type_params.size(); ++i)
        subst[tmpl.type_params[i]] = args[i].get();
      FunctionDef nf;
      nf.name = mangled;
      nf.line = tmpl.line;
      nf.source_file = tmpl.source_file;
      for (const auto& p : tmpl.params) {
        ParamDef np;
        np.name = p.name;
        np.is_mut = p.is_mut;
        np.ann = clone_type_ann(p.ann.get(), subst);
        if (p.default_val) np.default_val = clone_expr(p.default_val.get(), subst);
        nf.params.push_back(std::move(np));
      }
      nf.ret_ann = clone_type_ann(tmpl.ret_ann.get(), subst);
      for (const auto& st : tmpl.body)
        nf.body.push_back(clone_stmt(st.get(), subst));
      pending_funcs_.push_back(std::move(nf));
    }
    return mangled;
  }

  std::string instantiate_any(const std::string& resolved,
                              const std::vector<TypeAnnPtr>& args, int line) {
    if (generic_structs_.count(resolved))
      return instantiate_struct(resolved, args, line);
    if (generic_enums_.count(resolved))
      return instantiate_enum(resolved, args, line);
    if (generic_funcs_.count(resolved))
      return instantiate_func(resolved, args, line);
    diag::fail(line, 0, "'" + resolved + "' is not generic");
  }

  void rewrite_type_ann(TypeAnn* ta, int line) {
    if (!ta) return;
    if (ta->is_func) {
      for (auto& fp : ta->fn_params) rewrite_type_ann(fp.get(), line);
      if (ta->fn_ret) rewrite_type_ann(ta->fn_ret.get(), line);
      return;
    }
    if (ta->elem) {
      rewrite_type_ann(ta->elem.get(), line);
      return;
    }
    if (ta->key && ta->val) {
      rewrite_type_ann(ta->key.get(), line);
      rewrite_type_ann(ta->val.get(), line);
      return;
    }
    for (auto& arg : ta->type_args) rewrite_type_ann(arg.get(), line);
    if (!ta->type_args.empty()) {
      std::string resolved;
      if (!is_generic_template(ta->name, resolved))
        diag::fail(line, 0, "type '" + ta->name + "' is not generic");
      ta->name = instantiate_any(resolved, ta->type_args, line);
      ta->type_args.clear();
    } else {
      std::string resolved;
      if (is_generic_template(ta->name, resolved) &&
          (generic_structs_.count(resolved) || generic_enums_.count(resolved))) {
        diag::fail(line, 0,
                   "generic type '" + ta->name + "' requires type arguments [...]");
      }
    }
  }

  void rewrite_expr(ExprPtr& e) {
    if (!e) return;
    if (auto* gi = dynamic_cast<GenericInst*>(e.get())) {
      for (auto& ta : gi->type_args) rewrite_type_ann(ta.get(), gi->line);
      std::string bpath, resolved;
      if (!extract_dotted_path(gi->base.get(), bpath) ||
          !is_generic_template(bpath, resolved)) {
        diag::fail(gi->line, 0,
                   "'" + bpath + "' is not a generic type or function");
      }
      std::string mangled = instantiate_any(resolved, gi->type_args, gi->line);
      e = make_dotted_expr(mangled, gi->line);
      return;
    }
    if (auto* ix = dynamic_cast<Index*>(e.get())) {
      rewrite_expr(ix->base);
      std::string bpath, resolved, apath;
      if (extract_dotted_path(ix->base.get(), bpath) &&
          is_generic_template(bpath, resolved) &&
          extract_dotted_path(ix->index.get(), apath)) {
        std::vector<TypeAnnPtr> args;
        auto ta = std::make_unique<TypeAnn>();
        ta->name = apath;
        rewrite_type_ann(ta.get(), ix->line);
        args.push_back(std::move(ta));
        std::string mangled = instantiate_any(resolved, args, ix->line);
        e = make_dotted_expr(mangled, ix->line);
        return;
      }
      rewrite_expr(ix->index);
      return;
    }
    if (auto* u = dynamic_cast<UnaryOp*>(e.get())) {
      rewrite_expr(u->operand);
    } else if (auto* b = dynamic_cast<BinOp*>(e.get())) {
      rewrite_expr(b->left);
      rewrite_expr(b->right);
    } else if (auto* c = dynamic_cast<Call*>(e.get())) {
      rewrite_expr(c->func);
      for (auto& a : c->args) rewrite_expr(a);
    } else if (auto* sl = dynamic_cast<Slice*>(e.get())) {
      rewrite_expr(sl->base);
      rewrite_expr(sl->start);
      rewrite_expr(sl->end_excl);
    } else if (auto* fg = dynamic_cast<FieldGet*>(e.get())) {
      rewrite_expr(fg->base);
    } else if (auto* tr = dynamic_cast<TryExpr*>(e.get())) {
      rewrite_expr(tr->operand);
    } else if (auto* al = dynamic_cast<ArrayLit*>(e.get())) {
      for (auto& el : al->elems) rewrite_expr(el);
    } else if (auto* dl = dynamic_cast<DictLit*>(e.get())) {
      for (auto& [k, v] : dl->entries) {
        rewrite_expr(k);
        rewrite_expr(v);
      }
    } else if (auto* lam = dynamic_cast<Lambda*>(e.get())) {
      for (auto& p : lam->params) {
        if (p.ann) rewrite_type_ann(p.ann.get(), lam->line);
      }
      if (lam->ret_ann) rewrite_type_ann(lam->ret_ann.get(), lam->line);
      for (auto& st : lam->body) rewrite_stmt(st.get());
    } else if (auto* rg = dynamic_cast<Range*>(e.get())) {
      rewrite_expr(rg->start);
      rewrite_expr(rg->end_excl);
    }
  }

  void rewrite_stmt(Stmt* s) {
    if (!s) return;
    if (auto* es = dynamic_cast<ExprStmt*>(s)) {
      rewrite_expr(es->expr);
    } else if (auto* l = dynamic_cast<Let*>(s)) {
      if (l->ann) rewrite_type_ann(l->ann.get(), l->line);
      rewrite_expr(l->value);
    } else if (auto* a = dynamic_cast<Assign*>(s)) {
      rewrite_expr(a->value);
    } else if (auto* a = dynamic_cast<IndexAssign*>(s)) {
      rewrite_expr(a->base);
      rewrite_expr(a->index);
      rewrite_expr(a->value);
    } else if (auto* a = dynamic_cast<FieldAssign*>(s)) {
      rewrite_expr(a->base);
      rewrite_expr(a->value);
    } else if (auto* a = dynamic_cast<AugAssign*>(s)) {
      rewrite_expr(a->value);
    } else if (auto* rt = dynamic_cast<Return*>(s)) {
      rewrite_expr(rt->value);
    } else if (auto* d = dynamic_cast<Defer*>(s)) {
      rewrite_stmt(d->stmt.get());
    } else if (auto* i = dynamic_cast<If*>(s)) {
      rewrite_expr(i->cond);
      for (auto& st : i->then_body) rewrite_stmt(st.get());
      for (auto& [ec, eb] : i->elifs) {
        rewrite_expr(ec);
        for (auto& st : eb) rewrite_stmt(st.get());
      }
      for (auto& st : i->else_body) rewrite_stmt(st.get());
    } else if (auto* w = dynamic_cast<While*>(s)) {
      rewrite_expr(w->cond);
      for (auto& st : w->body) rewrite_stmt(st.get());
    } else if (auto* f = dynamic_cast<For*>(s)) {
      rewrite_expr(f->iterable);
      for (auto& st : f->body) rewrite_stmt(st.get());
    } else if (auto* m = dynamic_cast<Match*>(s)) {
      rewrite_expr(m->scrutinee);
      for (auto& arm : m->arms) {
        if (arm.pat.kind == PatternKind::Variant &&
            !arm.pat.enum_type_args.empty()) {
          for (auto& ta : arm.pat.enum_type_args)
            rewrite_type_ann(ta.get(), arm.pat.line);
          std::string resolved;
          if (!is_generic_template(arm.pat.enum_name, resolved) ||
              !generic_enums_.count(resolved)) {
            diag::fail(arm.pat.line, 0,
                       "enum '" + arm.pat.enum_name + "' is not generic");
          }
          arm.pat.enum_name =
              instantiate_enum(resolved, arm.pat.enum_type_args, arm.pat.line);
          arm.pat.enum_type_args.clear();
        }
        for (auto& st : arm.body) rewrite_stmt(st.get());
      }
    }
  }

  void rewrite_struct(StructDef& s) {
    cur_mod_ = mod_prefix_of_name(s.name);
    for (auto& fd : s.fields) {
      if (fd.ann) rewrite_type_ann(fd.ann.get(), s.line);
      if (fd.default_val) rewrite_expr(fd.default_val);
    }
  }

  void rewrite_enum(EnumDef& e) {
    cur_mod_ = mod_prefix_of_name(e.name);
    for (auto& vd : e.variants) {
      for (auto& f : vd.fields) rewrite_type_ann(f.get(), vd.line);
    }
  }

  void rewrite_func(FunctionDef& f) {
    cur_mod_ = mod_prefix_of_name(f.name);
    for (auto& p : f.params) {
      if (p.ann) rewrite_type_ann(p.ann.get(), f.line);
      if (p.default_val) rewrite_expr(p.default_val);
    }
    if (f.ret_ann) rewrite_type_ann(f.ret_ann.get(), f.line);
    for (auto& st : f.body) rewrite_stmt(st.get());
  }
};

}  // namespace

void monomorphize(Program& program) {
  Monomorphizer(program).run();
}
