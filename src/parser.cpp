#include "parser.hpp"
#include "diag.hpp"
#include "lexer.hpp"
#include <cctype>
#include <set>
#include <stdexcept>

namespace {

class Parser {
 public:
  explicit Parser(std::vector<Token> toks) : tokens_(std::move(toks)) {}

  Program parse() {
    skip_nl();
    Program p;
    while (!at_end()) {
      if (check(TokKind::Ident) && cur().value == "pub") {
        advance();
        if (check(TokKind::Import)) {
          ImportDecl imp = parse_import_decl();
          imp.is_pub = true;
          p.imports.push_back(std::move(imp));
          skip_nl();
          continue;
        }
        if (check(TokKind::Ident) && cur().value == "from") {
          ImportDecl imp = parse_from_import_decl();
          imp.is_pub = true;
          p.imports.push_back(std::move(imp));
          skip_nl();
          continue;
        }
        if (check(TokKind::Struct))
          p.structs.push_back(parse_struct());
        else if (check(TokKind::Enum))
          p.enums.push_back(parse_enum());
        else if (check(TokKind::Ident) && cur().value == "interface")
          p.interfaces.push_back(parse_interface());
        else if (check(TokKind::Const))
          p.consts.push_back(parse_const());
        else if (check(TokKind::Extern))
          p.funcs.push_back(parse_extern_func());
        else if (check(TokKind::Def))
          p.funcs.push_back(parse_func());
        else
          diag::fail(cur().line, cur().col,
                     "expected 'import', 'from', 'def', 'extern', 'struct', 'enum', 'interface', or 'const' after 'pub'");
        skip_nl();
        continue;
      }
      if (check(TokKind::Ident) && cur().value == "private") {
        advance();
        if (check(TokKind::Struct)) {
          auto s = parse_struct();
          s.is_private = true;
          p.structs.push_back(std::move(s));
        } else if (check(TokKind::Enum)) {
          auto e = parse_enum();
          e.is_private = true;
          p.enums.push_back(std::move(e));
        } else if (check(TokKind::Ident) && cur().value == "interface") {
          auto id = parse_interface();
          id.is_private = true;
          p.interfaces.push_back(std::move(id));
        } else if (check(TokKind::Const)) {
          auto c = parse_const();
          c.is_private = true;
          p.consts.push_back(std::move(c));
        } else if (check(TokKind::Extern)) {
          auto fn = parse_extern_func();
          fn.is_private = true;
          p.funcs.push_back(std::move(fn));
        } else if (check(TokKind::Def)) {
          auto fn = parse_func();
          fn.is_private = true;
          p.funcs.push_back(std::move(fn));
        } else {
          diag::fail(cur().line, cur().col,
                     "expected 'def', 'extern', 'struct', 'enum', 'interface', or 'const' after 'private'");
        }
        skip_nl();
        continue;
      }
      if (check(TokKind::Import)) {
        p.imports.push_back(parse_import_decl());
        skip_nl();
        continue;
      }
      if (check(TokKind::Ident) && cur().value == "from") {
        p.imports.push_back(parse_from_import_decl());
        skip_nl();
        continue;
      }
      if (check(TokKind::Link)) {
        std::string lk = parse_link();
        if (!lk.empty()) p.links.push_back(std::move(lk));
        skip_nl();
        continue;
      }
      if (check(TokKind::Struct))
        p.structs.push_back(parse_struct());
      else if (check(TokKind::Enum))
        p.enums.push_back(parse_enum());
      else if (check(TokKind::Ident) && cur().value == "interface")
        p.interfaces.push_back(parse_interface());
      else if (check(TokKind::Ident) && cur().value == "impl")
        parse_impl(p);
      else if (check(TokKind::Const))
        p.consts.push_back(parse_const());
      else if (check(TokKind::Extern))
        p.funcs.push_back(parse_extern_func());
      else if (check(TokKind::Def))
        p.funcs.push_back(parse_func());
      else
        diag::fail(cur().line, cur().col,
                   "expected 'import', 'link', 'extern', 'def', 'struct', 'enum', 'interface', 'impl', or 'const'");
      skip_nl();
    }
    return p;
  }

 private:
  std::vector<Token> tokens_;
  size_t pos_ = 0;

  const Token& cur() const { return tokens_[pos_]; }
  bool at_end() const { return cur().kind == TokKind::Eof; }

  Token advance() {
    Token t = cur();
    if (!at_end()) ++pos_;
    return t;
  }

  bool check(TokKind k) const { return !at_end() && cur().kind == k; }

  bool match(TokKind k) {
    if (check(k)) {
      advance();
      return true;
    }
    return false;
  }

  Token expect(TokKind k, const std::string& msg) {
    if (!check(k)) {
      diag::fail(cur().line, cur().col,
                 msg + " (got " + tok_name(cur().kind) + " '" + cur().value +
                     "')");
    }
    return advance();
  }

  void skip_nl() {
    while (match(TokKind::Newline)) {
    }
  }

  bool at_block_end() const {
    return check(TokKind::End) || check(TokKind::Elif) || check(TokKind::Else) ||
           check(TokKind::Case) || check(TokKind::Eof);
  }

  std::string parse_link() {
    expect(TokKind::Link, "expected 'link'");
    std::string arg =
        expect(TokKind::String, "expected linker argument string").value;
    if (match(TokKind::If)) {
      Token plat = expect(TokKind::Ident,
                          "expected platform name after 'if' (windows, linux, macos, unix)");
      const std::string& pv = plat.value;
      bool active = false;
      if (pv == "windows" || pv == "win32") {
#ifdef _WIN32
        active = true;
#endif
      } else if (pv == "linux") {
#ifdef __linux__
        active = true;
#endif
      } else if (pv == "macos" || pv == "darwin") {
#ifdef __APPLE__
        active = true;
#endif
      } else if (pv == "unix") {
#ifndef _WIN32
        active = true;
#endif
      } else {
        diag::fail(plat.line, plat.col,
                   "unknown link platform '" + pv +
                       "' (expected windows, linux, macos, or unix)");
      }
      if (!active) return "";
    }
    return arg;
  }

  ImportDecl parse_import_decl() {
    expect(TokKind::Import, "expected 'import'");
    ImportDecl imp;
    if (match(TokKind::String)) {
      imp.spec = tokens_[pos_ - 1].value;
      imp.mode = ImportMode::Flat;
      imp.path_literal = true;
      if (match(TokKind::As)) {
        imp.alias = expect(TokKind::Ident, "expected alias after 'as'").value;
        imp.mode = ImportMode::Qualified;
      }
      return imp;
    }
    std::string first = expect(TokKind::Ident, "expected module name or string path").value;
    if (match(TokKind::Dot)) {
      imp.spec = first;
      while (true) {
        imp.spec += ".";
        imp.spec += expect(TokKind::Ident, "expected identifier after '.'").value;
        if (!match(TokKind::Dot)) break;
      }
      imp.mode = ImportMode::Qualified;
      if (match(TokKind::As)) {
        imp.alias = expect(TokKind::Ident, "expected alias after 'as'").value;
      }
      return imp;
    }
    imp.spec = first;
    imp.mode = ImportMode::Qualified;
    if (match(TokKind::As)) {
      imp.alias = expect(TokKind::Ident, "expected alias after 'as'").value;
    }
    return imp;
  }

  ImportDecl parse_from_import_decl() {
    advance();  // consume contextual 'from'
    ImportDecl imp;
    imp.mode = ImportMode::Selective;
    if (match(TokKind::String)) {
      imp.spec = tokens_[pos_ - 1].value;
      imp.path_literal = true;
    } else {
      imp.spec = expect(TokKind::Ident, "expected module name after 'from'").value;
      while (match(TokKind::Dot)) {
        imp.spec += ".";
        imp.spec += expect(TokKind::Ident, "expected identifier after '.'").value;
      }
    }
    expect(TokKind::Import, "expected 'import' after module path in 'from' import");
    bool paren = match(TokKind::LParen);
    if (paren) skip_nl();
    while (true) {
      SelectiveItem item;
      item.orig = expect(TokKind::Ident, "expected symbol name in selective import").value;
      if (match(TokKind::As)) {
        item.alias = expect(TokKind::Ident, "expected alias after 'as'").value;
      }
      imp.selective.push_back(std::move(item));
      if (paren) skip_nl();
      if (!match(TokKind::Comma)) break;
      if (paren) {
        skip_nl();
        if (check(TokKind::RParen)) break;
      }
    }
    if (paren) {
      skip_nl();
      expect(TokKind::RParen, "expected ')' after selective import list");
    }
    return imp;
  }

  ConstDef parse_const() {
    Token start = expect(TokKind::Const, "expected 'const'");
    Token name = expect(TokKind::Ident, "expected constant name");
    ConstDef cd;
    cd.name = name.value;
    cd.line = start.line;
    if (match(TokKind::Colon)) cd.ann = parse_type_ann();
    expect(TokKind::Eq, "expected '=' in const declaration");
    cd.value = parse_expr();
    return cd;
  }

  std::vector<std::string> parse_type_params(
      std::vector<std::vector<std::string>>* bounds_out = nullptr) {
    expect(TokKind::LBracket, "expected '[' for type parameters");
    std::vector<std::string> params;
    std::set<std::string> seen;
    if (check(TokKind::RBracket))
      diag::fail(cur().line, cur().col, "empty type parameter list '[]'");
    while (true) {
      Token tp = expect(TokKind::Ident, "expected type parameter name");
      if (!seen.insert(tp.value).second)
        diag::fail(tp.line, tp.col,
                   "duplicate type parameter '" + tp.value + "'");
      params.push_back(tp.value);
      std::vector<std::string> bnds;
      if (match(TokKind::Colon)) {
        while (true) {
          std::string bn =
              expect(TokKind::Ident, "expected interface name after ':'").value;
          while (match(TokKind::Dot)) {
            bn += ".";
            bn += expect(TokKind::Ident, "expected interface name after '.'")
                      .value;
          }
          bnds.push_back(std::move(bn));
          if (!match(TokKind::Plus)) break;
        }
      }
      if (bounds_out) bounds_out->push_back(std::move(bnds));
      if (!match(TokKind::Comma)) break;
      if (check(TokKind::RBracket)) break;
    }
    expect(TokKind::RBracket, "expected ']' after type parameters");
    return params;
  }

  InterfaceDef parse_interface() {
    Token start = advance();  // consume contextual 'interface'
    Token name = expect(TokKind::Ident, "expected interface name");
    skip_nl();
    InterfaceDef id;
    id.name = name.value;
    id.line = start.line;
    while (!check(TokKind::End) && !at_end()) {
      Token dtok =
          expect(TokKind::Def, "expected 'def' for interface method signature");
      InterfaceMethodSig ms;
      ms.line = dtok.line;
      ms.name = expect(TokKind::Ident, "expected method name").value;
      expect(TokKind::LParen, "expected '(' after interface method name");
      if (!check(TokKind::RParen)) {
        while (true) {
          ParamDef pd;
          if (check(TokKind::Ident) && cur().value == "mut" &&
              pos_ + 1 < tokens_.size() &&
              tokens_[pos_ + 1].kind == TokKind::Ident) {
            advance();
            pd.is_mut = true;
          }
          pd.name = expect(TokKind::Ident, "expected parameter name").value;
          if (match(TokKind::Colon)) pd.ann = parse_type_ann();
          ms.params.push_back(std::move(pd));
          if (!match(TokKind::Comma)) break;
          if (check(TokKind::RParen)) break;
        }
      }
      expect(TokKind::RParen, "expected ')' after interface method parameters");
      if (match(TokKind::Arrow)) ms.ret_ann = parse_type_ann();
      id.methods.push_back(std::move(ms));
      skip_nl();
    }
    expect(TokKind::End, "expected 'end' to close interface");
    return id;
  }

  void parse_impl(Program& p) {
    Token start = advance();  // contextual 'impl'
    Token first =
        expect(TokKind::Ident, "expected type or interface name after 'impl'");
    std::string first_name = first.value;
    while (match(TokKind::Dot)) {
      Token seg = expect(TokKind::Ident,
                         "expected identifier after '.' in impl header");
      first_name += "." + seg.value;
    }
    std::string iface_name;
    std::string target_type;
    std::vector<std::string> tparams;
    std::vector<std::vector<std::string>> tbounds;

    if (match(TokKind::For)) {
      iface_name = first_name;
      Token tt =
          expect(TokKind::Ident, "expected target type name after 'for'");
      target_type = tt.value;
      if (check(TokKind::LBracket)) tparams = parse_type_params(&tbounds);
    } else {
      if (first_name.find('.') != std::string::npos)
        diag::fail(first.line, first.col,
                   "impl target type '" + first_name +
                       "' cannot be module-qualified");
      target_type = first_name;
      if (check(TokKind::LBracket)) tparams = parse_type_params(&tbounds);
    }

    if (!iface_name.empty()) {
      ImplCheck ic;
      ic.iface_name = iface_name;
      ic.target_type = target_type;
      ic.type_params = tparams;
      ic.line = start.line;
      p.impl_checks.push_back(std::move(ic));
    }

    skip_nl();
    while (!check(TokKind::End) && !at_end()) {
      if (!check(TokKind::Def))
        diag::fail(cur().line, cur().col,
                   "expected 'def' or 'end' inside impl block");
      FunctionDef fn = parse_func();
      if (!fn.recv_type.empty())
        diag::fail(fn.line, 0,
                   "method inside 'impl " + target_type +
                       "' should not repeat receiver type prefix");
      if (!fn.type_params.empty())
        diag::fail(fn.line, 0,
                   "method '" + fn.name + "' inside 'impl " + target_type +
                       "' cannot declare its own type parameters (put them on the impl header)");
      fn.recv_type = target_type;
      fn.name = target_type + "." + fn.name;
      if (!tparams.empty()) {
        fn.type_params = tparams;
        fn.type_bounds = tbounds;
      }
      if (!fn.params.empty() && fn.params[0].name == "self" &&
          !fn.params[0].ann) {
        auto ta = std::make_unique<TypeAnn>();
        ta->name = target_type;
        for (const auto& tp : tparams) {
          auto arg = std::make_unique<TypeAnn>();
          arg->name = tp;
          ta->type_args.push_back(std::move(arg));
        }
        fn.params[0].ann = std::move(ta);
      }
      p.funcs.push_back(std::move(fn));
      skip_nl();
    }
    expect(TokKind::End, "expected 'end' to close impl block");
  }

  StructDef parse_struct() {
    Token start = expect(TokKind::Struct, "expected 'struct'");
    Token name = expect(TokKind::Ident, "expected struct name");
    std::vector<std::string> tparams;
    std::vector<std::vector<std::string>> tbounds;
    if (check(TokKind::LBracket)) tparams = parse_type_params(&tbounds);
    skip_nl();
    StructDef sd;
    sd.name = name.value;
    sd.type_params = std::move(tparams);
    sd.type_bounds = std::move(tbounds);
    sd.line = start.line;
    while (!check(TokKind::End) && !at_end()) {
      FieldDef fd;
      Token ftok = expect(TokKind::Ident, "expected field name");
      fd.name = ftok.value;
      fd.line = ftok.line;
      if (match(TokKind::Colon)) fd.ann = parse_type_ann();
      if (match(TokKind::Eq)) fd.default_val = parse_expr();
      sd.fields.push_back(std::move(fd));
      skip_nl();
    }
    expect(TokKind::End, "expected 'end' to close struct");
    if (sd.fields.empty())
      diag::fail(sd.line, 0, "struct '" + sd.name + "' has no fields");
    return sd;
  }

  EnumDef parse_enum() {
    Token start = expect(TokKind::Enum, "expected 'enum'");
    Token name = expect(TokKind::Ident, "expected enum name");
    std::vector<std::string> tparams;
    std::vector<std::vector<std::string>> tbounds;
    if (check(TokKind::LBracket)) tparams = parse_type_params(&tbounds);
    skip_nl();
    EnumDef ed;
    ed.name = name.value;
    ed.type_params = std::move(tparams);
    ed.type_bounds = std::move(tbounds);
    ed.line = start.line;
    std::set<std::string> seen;
    while (!check(TokKind::End) && !at_end()) {
      Token vtok = expect(TokKind::Ident, "expected variant name");
      if (!seen.insert(vtok.value).second)
        diag::fail(vtok.line, vtok.col,
                   "duplicate variant '" + vtok.value + "' in enum '" +
                       ed.name + "'");
      VariantDef vd;
      vd.name = vtok.value;
      vd.line = vtok.line;
      if (match(TokKind::LParen)) {
        if (!check(TokKind::RParen)) {
          while (true) {
            vd.fields.push_back(parse_type_ann());
            if (!match(TokKind::Comma)) break;
            if (check(TokKind::RParen)) break;
          }
        }
        expect(TokKind::RParen, "expected ')' after variant payload types");
      }
      ed.variants.push_back(std::move(vd));
      skip_nl();
    }
    expect(TokKind::End, "expected 'end' to close enum");
    if (ed.variants.empty())
      diag::fail(ed.line, 0, "enum '" + ed.name + "' has no variants");
    return ed;
  }

  FunctionDef parse_func_sig(bool extern_fn) {
    bool is_dyn = false;
    if (extern_fn) {
      expect(TokKind::Extern, "expected 'extern'");
      if (check(TokKind::Ident) && cur().value == "dyn") {
        advance();
        is_dyn = true;
      }
    }
    Token start = expect(TokKind::Def, "expected 'def'");
    Token name = expect(TokKind::Ident, "expected function name");
    std::string recv_type;
    std::string full_name = name.value;
    std::vector<std::string> tparams;
    std::vector<std::vector<std::string>> tbounds;
    if (!extern_fn && check(TokKind::LBracket)) {
      tparams = parse_type_params(&tbounds);
      if (match(TokKind::Dot)) {
        Token mname = expect(TokKind::Ident, "expected method name after '.'");
        recv_type = name.value;
        full_name = name.value + "." + mname.value;
      }
    } else if (!extern_fn && match(TokKind::Dot)) {
      Token mname = expect(TokKind::Ident, "expected method name after '.'");
      recv_type = name.value;
      full_name = name.value + "." + mname.value;
    }
    std::string abi_sym;
    if (extern_fn && match(TokKind::As)) {
      if (is_dyn)
        diag::fail(cur().line, cur().col,
                   "extern dyn def cannot have an 'as' symbol alias");
      Token sym_tok =
          expect(TokKind::String, "expected quoted C symbol after 'as'");
      abi_sym = sym_tok.value;
      if (abi_sym.empty())
        diag::fail(sym_tok.line, sym_tok.col,
                   "extern 'as' symbol cannot be empty");
      for (unsigned char ch : abi_sym) {
        bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                  (ch >= '0' && ch <= '9') || ch == '_' || ch == '$' ||
                  ch == '.';
        if (!ok)
          diag::fail(sym_tok.line, sym_tok.col,
                     "invalid character in extern 'as' symbol '" + abi_sym +
                         "'");
      }
    }
    expect(TokKind::LParen, "expected '('");
    skip_nl();
    std::vector<ParamDef> params;
    bool is_variadic = false;
    bool seen_default = false;
    if (!check(TokKind::RParen)) {
      while (true) {
        skip_nl();
        if (check(TokKind::Ellipsis)) {
          Token el = advance();
          if (!extern_fn)
            diag::fail(el.line, el.col,
                       "variadic '...' is only allowed in extern def");
          if (params.empty())
            diag::fail(el.line, el.col,
                       "variadic extern def requires at least one fixed parameter");
          is_variadic = true;
          break;
        }
        ParamDef pd;
        if (!extern_fn && check(TokKind::Ident) && cur().value == "mut" &&
            pos_ + 1 < tokens_.size() &&
            tokens_[pos_ + 1].kind == TokKind::Ident) {
          advance();
          pd.is_mut = true;
        }
        Token ptok = expect(TokKind::Ident, "expected parameter");
        pd.name = ptok.value;
        if (match(TokKind::Colon)) pd.ann = parse_type_ann();
        if (match(TokKind::Eq)) {
          if (extern_fn)
            diag::fail(ptok.line, ptok.col,
                       "extern def parameters cannot have default values");
          if (pd.is_mut)
            diag::fail(ptok.line, ptok.col,
                       "'mut' parameter '" + pd.name +
                           "' cannot have a default value");
          pd.default_val = parse_expr();
          seen_default = true;
        } else if (seen_default) {
          diag::fail(ptok.line, ptok.col,
                     "non-default parameter '" + pd.name +
                         "' cannot follow a default parameter");
        }
        params.push_back(std::move(pd));
        skip_nl();
        if (!match(TokKind::Comma)) break;
        skip_nl();
        if (check(TokKind::RParen)) break;  // trailing comma
      }
    }
    expect(TokKind::RParen, "expected ')'");
    TypeAnnPtr ret_ann;
    if (match(TokKind::Arrow)) ret_ann = parse_type_ann();
    FunctionDef fn;
    fn.name = std::move(full_name);
    fn.recv_type = recv_type;
    fn.type_params = tparams;
    fn.type_bounds = std::move(tbounds);
    if (!recv_type.empty() && !params.empty() && params[0].name == "self" &&
        !params[0].ann) {
      auto ta = std::make_unique<TypeAnn>();
      ta->name = recv_type;
      for (const auto& tp : tparams) {
        auto arg = std::make_unique<TypeAnn>();
        arg->name = tp;
        ta->type_args.push_back(std::move(arg));
      }
      params[0].ann = std::move(ta);
    }
    fn.abi_name = std::move(abi_sym);
    fn.params = std::move(params);
    fn.ret_ann = std::move(ret_ann);
    fn.line = start.line;
    fn.is_extern = extern_fn;
    fn.is_dyn = is_dyn;
    fn.is_variadic = is_variadic;
    return fn;
  }

  FunctionDef parse_extern_func() {
    FunctionDef fn = parse_func_sig(true);
    if (!at_end() && !check(TokKind::Newline))
      diag::fail(cur().line, cur().col,
                 "expected newline after extern def signature");
    return fn;
  }

  FunctionDef parse_func() {
    FunctionDef fn = parse_func_sig(false);
    skip_nl();
    fn.body = parse_block({TokKind::End});
    expect(TokKind::End, "expected 'end' to close function");
    return fn;
  }

  std::vector<StmtPtr> parse_block(const std::set<TokKind>& stop) {
    std::vector<StmtPtr> stmts;
    skip_nl();
    while (!at_end()) {
      if (stop.count(cur().kind)) return stmts;
      stmts.push_back(parse_stmt());
      skip_nl();
    }
    diag::fail(cur().line, cur().col, "unexpected end of file in block");
  }

  StmtPtr parse_stmt() {
    int line = cur().line;
    if (match(TokKind::Let)) {
      auto s = std::make_unique<Let>();
      s->line = line;
      s->name = expect(TokKind::Ident, "expected name after let").value;
      if (match(TokKind::Colon)) s->ann = parse_type_ann();
      expect(TokKind::Eq, "expected '='");
      s->value = parse_expr();
      return s;
    }
    if (check(TokKind::Def)) {
      // Nested def desugars to: let name = fn(params...) [-> ret] body end
      advance();
      Token fn_name = expect(TokKind::Ident, "expected nested function name");
      auto lam = std::make_unique<Lambda>();
      lam->line = line;
      expect(TokKind::LParen, "expected '(' after nested function name");
      if (!check(TokKind::RParen)) {
        while (true) {
          Token pn = expect(TokKind::Ident, "expected parameter name");
          TypeAnnPtr ann;
          if (match(TokKind::Colon)) ann = parse_type_ann();
          lam->params.push_back({pn.value, std::move(ann), nullptr});
          if (!match(TokKind::Comma)) break;
        }
      }
      expect(TokKind::RParen, "expected ')' after nested function parameters");
      if (match(TokKind::Arrow)) lam->ret_ann = parse_type_ann();
      skip_nl();
      lam->body = parse_block({TokKind::End});
      expect(TokKind::End, "expected 'end' to close nested function");
      auto s = std::make_unique<Let>();
      s->line = line;
      s->name = fn_name.value;
      s->value = std::move(lam);
      return s;
    }
    if (check(TokKind::If)) return parse_if();
    if (check(TokKind::Match)) return parse_match();
    if (check(TokKind::While)) return parse_while();
    if (check(TokKind::For)) return parse_for();
    if (match(TokKind::Return)) {
      auto s = std::make_unique<Return>();
      s->line = line;
      if (!check(TokKind::Newline) && !at_block_end()) s->value = parse_expr();
      return s;
    }
    if (match(TokKind::Break)) {
      auto s = std::make_unique<Break>();
      s->line = line;
      return s;
    }
    if (match(TokKind::Continue)) {
      auto s = std::make_unique<Continue>();
      s->line = line;
      return s;
    }
    if (match(TokKind::Pass)) {
      auto s = std::make_unique<Pass>();
      s->line = line;
      return s;
    }
    if (match(TokKind::Defer)) {
      auto s = std::make_unique<Defer>();
      s->line = line;
      s->stmt = parse_stmt();
      if (dynamic_cast<Return*>(s->stmt.get()) ||
          dynamic_cast<Break*>(s->stmt.get()) ||
          dynamic_cast<Continue*>(s->stmt.get()) ||
          dynamic_cast<Defer*>(s->stmt.get()))
        diag::fail(s->line, 0,
                   "defer cannot wrap return, break, continue, or defer");
      return s;
    }

    // Lookahead: assignment / augassign / index assign vs expression
    size_t save = pos_;
    if (check(TokKind::Ident)) {
      std::string name = advance().value;
      if (match(TokKind::Eq)) {
        auto s = std::make_unique<Assign>();
        s->line = line;
        s->name = name;
        s->value = parse_expr();
        return s;
      }
      for (auto [tk, op] : {std::pair{TokKind::PlusEq, "+"},
                            {TokKind::MinusEq, "-"},
                            {TokKind::StarEq, "*"},
                            {TokKind::SlashEq, "/"},
                            {TokKind::AmpEq, "&"},
                            {TokKind::PipeEq, "|"},
                            {TokKind::CaretEq, "^"},
                            {TokKind::ShlEq, "<<"},
                            {TokKind::ShrEq, ">>"}}) {
        if (match(tk)) {
          auto s = std::make_unique<AugAssign>();
          s->line = line;
          s->name = name;
          s->op = op;
          s->value = parse_expr();
          return s;
        }
      }
      pos_ = save;
    }

    size_t expr_start = pos_;
    ExprPtr e = parse_expr();
    if (match(TokKind::Eq)) {
      if (auto* idx = dynamic_cast<Index*>(e.get())) {
        auto s = std::make_unique<IndexAssign>();
        s->line = line;
        s->base = std::move(idx->base);
        s->index = std::move(idx->index);
        s->value = parse_expr();
        return s;
      }
      if (auto* fg = dynamic_cast<FieldGet*>(e.get())) {
        auto s = std::make_unique<FieldAssign>();
        s->line = line;
        s->base = std::move(fg->base);
        s->field = fg->field;
        s->value = parse_expr();
        return s;
      }
      diag::fail(line, 0, "invalid assignment target");
    }
    for (auto [tk, op] : {std::pair{TokKind::PlusEq, "+"},
                          {TokKind::MinusEq, "-"},
                          {TokKind::StarEq, "*"},
                          {TokKind::SlashEq, "/"},
                          {TokKind::AmpEq, "&"},
                          {TokKind::PipeEq, "|"},
                          {TokKind::CaretEq, "^"},
                          {TokKind::ShlEq, "<<"},
                          {TokKind::ShrEq, ">>"}}) {
      if (match(tk)) {
        ExprPtr rhs = parse_expr();
        size_t after_rhs = pos_;
        pos_ = expr_start;
        ExprPtr lhs_copy = parse_expr();
        pos_ = after_rhs;
        auto bin = std::make_unique<BinOp>();
        bin->line = line;
        bin->op = op;
        bin->left = std::move(lhs_copy);
        bin->right = std::move(rhs);
        if (auto* idx = dynamic_cast<Index*>(e.get())) {
          auto s = std::make_unique<IndexAssign>();
          s->line = line;
          s->base = std::move(idx->base);
          s->index = std::move(idx->index);
          s->value = std::move(bin);
          return s;
        }
        if (auto* fg = dynamic_cast<FieldGet*>(e.get())) {
          auto s = std::make_unique<FieldAssign>();
          s->line = line;
          s->base = std::move(fg->base);
          s->field = fg->field;
          s->value = std::move(bin);
          return s;
        }
        diag::fail(line, 0, "invalid augmented assignment target");
      }
    }
    auto s = std::make_unique<ExprStmt>();
    s->line = line;
    s->expr = std::move(e);
    return s;
  }

  StmtPtr parse_if() {
    Token start = expect(TokKind::If, "expected if");
    auto s = std::make_unique<If>();
    s->line = start.line;
    s->cond = parse_expr();
    skip_nl();
    s->then_body = parse_block({TokKind::Elif, TokKind::Else, TokKind::End});
    while (match(TokKind::Elif)) {
      ExprPtr c = parse_expr();
      skip_nl();
      auto body = parse_block({TokKind::Elif, TokKind::Else, TokKind::End});
      s->elifs.emplace_back(std::move(c), std::move(body));
    }
    if (match(TokKind::Else)) {
      s->has_else = true;
      skip_nl();
      s->else_body = parse_block({TokKind::End});
    }
    expect(TokKind::End, "expected 'end' to close if");
    return s;
  }

  Pattern parse_pattern() {
    Pattern pat;
    pat.line = cur().line;
    if (check(TokKind::Ident) && cur().value == "_") {
      advance();
      pat.kind = PatternKind::Wildcard;
      return pat;
    }
    if (match(TokKind::True)) {
      pat.kind = PatternKind::Bool;
      pat.bool_val = true;
      return pat;
    }
    if (match(TokKind::False)) {
      pat.kind = PatternKind::Bool;
      pat.bool_val = false;
      return pat;
    }
    if (check(TokKind::Int)) {
      pat.kind = PatternKind::Int;
      pat.int_val = std::stoll(advance().value);
      return pat;
    }
    if (match(TokKind::Minus)) {
      Token num = expect(TokKind::Int, "expected integer literal after '-' in pattern");
      pat.kind = PatternKind::Int;
      pat.int_val = -std::stoll(num.value);
      return pat;
    }
    if (check(TokKind::String)) {
      pat.kind = PatternKind::String;
      pat.str_val = advance().value;
      return pat;
    }
    if (check(TokKind::Ident)) {
      std::string first = advance().value;
      if (match(TokKind::LBracket)) {
        while (true) {
          pat.enum_type_args.push_back(parse_type_ann());
          if (!match(TokKind::Comma)) break;
          if (check(TokKind::RBracket)) break;
        }
        expect(TokKind::RBracket, "expected ']' after enum type arguments");
        expect(TokKind::Dot, "expected '.' after enum type arguments");
        pat.enum_name = first;
        pat.variant_name =
            expect(TokKind::Ident, "expected variant name after '.'").value;
      } else {
        expect(TokKind::Dot, "expected '.' in enum variant pattern");
        std::string second =
            expect(TokKind::Ident, "expected variant name after '.'").value;
        if (match(TokKind::LBracket)) {
          while (true) {
            pat.enum_type_args.push_back(parse_type_ann());
            if (!match(TokKind::Comma)) break;
            if (check(TokKind::RBracket)) break;
          }
          expect(TokKind::RBracket, "expected ']' after enum type arguments");
          expect(TokKind::Dot, "expected '.' after enum type arguments");
          pat.enum_name = first + "." + second;
          pat.variant_name =
              expect(TokKind::Ident, "expected variant name after '.'").value;
        } else if (match(TokKind::Dot)) {
          std::string third =
              expect(TokKind::Ident, "expected variant name after '.'").value;
          pat.enum_name = first + "." + second;
          pat.variant_name = third;
        } else {
          pat.enum_name = first;
          pat.variant_name = second;
        }
      }
      pat.kind = PatternKind::Variant;
      if (match(TokKind::LParen)) {
        if (!check(TokKind::RParen)) {
          while (true) {
            pat.bindings.push_back(
                expect(TokKind::Ident, "expected binding name or '_' in pattern").value);
            if (!match(TokKind::Comma)) break;
            if (check(TokKind::RParen)) break;
          }
        }
        expect(TokKind::RParen, "expected ')' after variant pattern bindings");
      }
      return pat;
    }
    diag::fail(cur().line, cur().col, "expected match pattern");
  }

  StmtPtr parse_match() {
    Token start = expect(TokKind::Match, "expected 'match'");
    auto s = std::make_unique<Match>();
    s->line = start.line;
    s->scrutinee = parse_expr();
    skip_nl();
    while (check(TokKind::Case)) {
      Token ctok = advance();
      MatchArm arm;
      arm.line = ctok.line;
      arm.pat = parse_pattern();
      expect(TokKind::Colon, "expected ':' after match pattern");
      skip_nl();
      arm.body = parse_block({TokKind::Case, TokKind::End});
      s->arms.push_back(std::move(arm));
    }
    expect(TokKind::End, "expected 'end' to close match");
    if (s->arms.empty())
      diag::fail(s->line, 0, "match statement requires at least one 'case' arm");
    return s;
  }

  StmtPtr parse_while() {
    Token start = expect(TokKind::While, "expected while");
    auto s = std::make_unique<While>();
    s->line = start.line;
    s->cond = parse_expr();
    skip_nl();
    s->body = parse_block({TokKind::End});
    expect(TokKind::End, "expected 'end' to close while");
    return s;
  }

  StmtPtr parse_for() {
    Token start = expect(TokKind::For, "expected for");
    auto s = std::make_unique<For>();
    s->line = start.line;
    s->var = expect(TokKind::Ident, "expected loop variable").value;
    expect(TokKind::In, "expected 'in'");
    ExprPtr first = parse_expr();
    if (match(TokKind::DotDot)) {
      auto range = std::make_unique<Range>();
      range->line = start.line;
      range->start = std::move(first);
      range->end_excl = parse_expr();
      s->iterable = std::move(range);
    } else {
      s->iterable = std::move(first);
    }
    skip_nl();
    s->body = parse_block({TokKind::End});
    expect(TokKind::End, "expected 'end' to close for");
    return s;
  }

  ExprPtr parse_expr() { return parse_or(); }

  ExprPtr parse_or() {
    ExprPtr left = parse_and();
    while (match(TokKind::Or)) {
      auto b = std::make_unique<BinOp>();
      b->line = left->line;
      b->op = "or";
      b->left = std::move(left);
      b->right = parse_and();
      left = std::move(b);
    }
    return left;
  }

  ExprPtr parse_and() {
    ExprPtr left = parse_not();
    while (match(TokKind::And)) {
      auto b = std::make_unique<BinOp>();
      b->line = left->line;
      b->op = "and";
      b->left = std::move(left);
      b->right = parse_not();
      left = std::move(b);
    }
    return left;
  }

  ExprPtr parse_not() {
    if (match(TokKind::Not)) {
      auto u = std::make_unique<UnaryOp>();
      u->op = "not";
      u->operand = parse_not();
      return u;
    }
    return parse_comparison();
  }

  ExprPtr parse_comparison() {
    ExprPtr left = parse_bitor();
    while (true) {
      std::string op;
      if (match(TokKind::EqEq))
        op = "==";
      else if (match(TokKind::Neq))
        op = "!=";
      else if (match(TokKind::Lt))
        op = "<";
      else if (match(TokKind::Gt))
        op = ">";
      else if (match(TokKind::Lte))
        op = "<=";
      else if (match(TokKind::Gte))
        op = ">=";
      else if (match(TokKind::In))
        op = "in";
      else if (check(TokKind::Not) && pos_ + 1 < tokens_.size() &&
               tokens_[pos_ + 1].kind == TokKind::In) {
        advance();
        advance();
        op = "not in";
      } else
        break;
      auto b = std::make_unique<BinOp>();
      b->line = left->line;
      b->op = op;
      b->left = std::move(left);
      b->right = parse_bitor();
      left = std::move(b);
    }
    return left;
  }

  ExprPtr parse_bitor() {
    ExprPtr left = parse_bitxor();
    while (match(TokKind::Pipe)) {
      auto b = std::make_unique<BinOp>();
      b->line = left->line;
      b->op = "|";
      b->left = std::move(left);
      b->right = parse_bitxor();
      left = std::move(b);
    }
    return left;
  }

  ExprPtr parse_bitxor() {
    ExprPtr left = parse_bitand();
    while (match(TokKind::Caret)) {
      auto b = std::make_unique<BinOp>();
      b->line = left->line;
      b->op = "^";
      b->left = std::move(left);
      b->right = parse_bitand();
      left = std::move(b);
    }
    return left;
  }

  ExprPtr parse_bitand() {
    ExprPtr left = parse_shift();
    while (match(TokKind::Amp)) {
      auto b = std::make_unique<BinOp>();
      b->line = left->line;
      b->op = "&";
      b->left = std::move(left);
      b->right = parse_shift();
      left = std::move(b);
    }
    return left;
  }

  ExprPtr parse_shift() {
    ExprPtr left = parse_additive();
    while (true) {
      std::string op;
      if (match(TokKind::Shl))
        op = "<<";
      else if (match(TokKind::Shr))
        op = ">>";
      else
        break;
      auto b = std::make_unique<BinOp>();
      b->line = left->line;
      b->op = op;
      b->left = std::move(left);
      b->right = parse_additive();
      left = std::move(b);
    }
    return left;
  }

  ExprPtr parse_additive() {
    ExprPtr left = parse_multiplicative();
    while (true) {
      std::string op;
      if (match(TokKind::Plus))
        op = "+";
      else if (match(TokKind::Minus))
        op = "-";
      else
        break;
      ExprPtr rhs = parse_multiplicative();
      if (op == "+") {
        if (auto* ls = dynamic_cast<StringLit*>(left.get())) {
          if (auto* rs = dynamic_cast<StringLit*>(rhs.get())) {
            ls->value += rs->value;
            continue;
          }
        }
      }
      auto b = std::make_unique<BinOp>();
      b->line = left->line;
      b->op = op;
      b->left = std::move(left);
      b->right = std::move(rhs);
      left = std::move(b);
    }
    return left;
  }

  ExprPtr parse_multiplicative() {
    ExprPtr left = parse_unary();
    while (true) {
      std::string op;
      if (match(TokKind::Star))
        op = "*";
      else if (match(TokKind::Slash))
        op = "/";
      else if (match(TokKind::Percent))
        op = "%";
      else
        break;
      auto b = std::make_unique<BinOp>();
      b->line = left->line;
      b->op = op;
      b->left = std::move(left);
      b->right = parse_unary();
      left = std::move(b);
    }
    return left;
  }

  ExprPtr parse_unary() {
    if (match(TokKind::Minus)) {
      auto u = std::make_unique<UnaryOp>();
      u->line = tokens_[pos_ - 1].line;
      u->op = "-";
      u->operand = parse_unary();
      return u;
    }
    if (match(TokKind::Tilde)) {
      auto u = std::make_unique<UnaryOp>();
      u->line = tokens_[pos_ - 1].line;
      u->op = "~";
      u->operand = parse_unary();
      return u;
    }
    return parse_postfix();
  }

  ExprPtr parse_postfix() {
    ExprPtr e = parse_primary();
    while (true) {
        if (match(TokKind::LParen)) {
        auto c = std::make_unique<Call>();
        c->line = e->line;
        c->func = std::move(e);
        skip_nl();
        bool seen_named = false;
        if (!check(TokKind::RParen)) {
          while (true) {
            skip_nl();
            std::string aname;
            if (check(TokKind::Ident) && pos_ + 1 < tokens_.size() &&
                tokens_[pos_ + 1].kind == TokKind::Colon) {
              aname = advance().value;
              advance();  // consume ':'
              seen_named = true;
            } else if (seen_named) {
              diag::fail(cur().line, cur().col,
                         "positional argument cannot follow a named argument");
            }
            c->args.push_back(parse_expr());
            c->arg_names.push_back(std::move(aname));
            skip_nl();
            if (!match(TokKind::Comma)) break;
            skip_nl();
            if (check(TokKind::RParen)) break;  // trailing comma
          }
        }
        if (!seen_named) c->arg_names.clear();
        expect(TokKind::RParen, "expected ')'");
        e = std::move(c);
      } else if (check(TokKind::LBracket)) {
        // Speculative parse for generic instantiation: Name[T, U](...) /
        // Name[A, B].Variant / Name[[int]](...) / Name[Option[int]].Some
        std::vector<TypeAnnPtr> gargs;
        if ((dynamic_cast<Name*>(e.get()) || dynamic_cast<FieldGet*>(e.get())) &&
            try_parse_generic_args(gargs)) {
          auto gi = std::make_unique<GenericInst>();
          gi->line = e->line;
          gi->base = std::move(e);
          gi->type_args = std::move(gargs);
          e = std::move(gi);
          continue;
        }
        advance();  // consume '['
        if (match(TokKind::DotDot)) {
          auto sl = std::make_unique<Slice>();
          sl->line = e->line;
          sl->base = std::move(e);
          if (!check(TokKind::RBracket)) sl->end_excl = parse_expr();
          expect(TokKind::RBracket, "expected ']'");
          e = std::move(sl);
        } else {
          ExprPtr first = parse_expr();
          if (match(TokKind::DotDot)) {
            auto sl = std::make_unique<Slice>();
            sl->line = e->line;
            sl->base = std::move(e);
            sl->start = std::move(first);
            if (!check(TokKind::RBracket)) sl->end_excl = parse_expr();
            expect(TokKind::RBracket, "expected ']'");
            e = std::move(sl);
          } else {
            auto ix = std::make_unique<Index>();
            ix->line = e->line;
            ix->base = std::move(e);
            ix->index = std::move(first);
            expect(TokKind::RBracket, "expected ']'");
            e = std::move(ix);
          }
        }
      } else if (match(TokKind::Dot)) {
        auto fg = std::make_unique<FieldGet>();
        fg->line = e->line;
        fg->base = std::move(e);
        fg->field = expect(TokKind::Ident, "expected field name after '.'").value;
        e = std::move(fg);
      } else if (match(TokKind::Question)) {
        auto tr = std::make_unique<TryExpr>();
        tr->line = e->line;
        tr->operand = std::move(e);
        e = std::move(tr);
      } else if (check(TokKind::Newline)) {
        size_t j = pos_;
        while (j < tokens_.size() && tokens_[j].kind == TokKind::Newline) ++j;
        if (j < tokens_.size() && tokens_[j].kind == TokKind::Dot) {
          pos_ = j + 1;
          auto fg = std::make_unique<FieldGet>();
          fg->line = e->line;
          fg->base = std::move(e);
          fg->field =
              expect(TokKind::Ident, "expected field name after '.'").value;
          e = std::move(fg);
        } else {
          break;
        }
      } else
        break;
    }
    return e;
  }

  TypeAnnPtr try_parse_type_ann_speculative() {
    if (check(TokKind::LBracket)) {
      advance();
      auto el = try_parse_type_ann_speculative();
      if (!el || !match(TokKind::RBracket)) return nullptr;
      auto t = std::make_unique<TypeAnn>();
      t->elem = std::move(el);
      return t;
    }
    if (check(TokKind::LBrace)) {
      advance();
      auto k = try_parse_type_ann_speculative();
      if (!k || !match(TokKind::Colon)) return nullptr;
      auto v = try_parse_type_ann_speculative();
      if (!v || !match(TokKind::RBrace)) return nullptr;
      auto t = std::make_unique<TypeAnn>();
      t->key = std::move(k);
      t->val = std::move(v);
      return t;
    }
    if (!check(TokKind::Ident)) return nullptr;
    auto t = std::make_unique<TypeAnn>();
    t->name = advance().value;
    while (match(TokKind::Dot)) {
      if (!check(TokKind::Ident)) return nullptr;
      t->name += ".";
      t->name += advance().value;
    }
    if (match(TokKind::LBracket)) {
      if (check(TokKind::RBracket)) return nullptr;
      while (true) {
        auto arg = try_parse_type_ann_speculative();
        if (!arg) return nullptr;
        t->type_args.push_back(std::move(arg));
        if (!match(TokKind::Comma)) break;
        if (check(TokKind::RBracket)) break;
      }
      if (!match(TokKind::RBracket)) return nullptr;
    }
    return t;
  }

  bool try_parse_generic_args(std::vector<TypeAnnPtr>& out) {
    size_t saved = pos_;
    if (!match(TokKind::LBracket) || check(TokKind::RBracket)) {
      pos_ = saved;
      return false;
    }
    std::vector<TypeAnnPtr> args;
    while (true) {
      auto a = try_parse_type_ann_speculative();
      if (!a) {
        pos_ = saved;
        return false;
      }
      args.push_back(std::move(a));
      if (!match(TokKind::Comma)) break;
      if (check(TokKind::RBracket)) break;
    }
    if (!match(TokKind::RBracket)) {
      pos_ = saved;
      return false;
    }
    bool followed_by_call = check(TokKind::LParen);
    bool followed_by_dot_or_rparen =
        check(TokKind::Dot) || check(TokKind::RParen);
    if (!followed_by_call && !followed_by_dot_or_rparen) {
      pos_ = saved;
      return false;
    }
    bool compound = args.size() > 1 || args[0]->elem != nullptr ||
                    args[0]->key != nullptr || !args[0]->type_args.empty() ||
                    args[0]->is_func;
    if (followed_by_call || compound) {
      out = std::move(args);
      return true;
    }
    pos_ = saved;
    return false;
  }

  TypeAnnPtr parse_type_ann() {
    if (match(TokKind::Fn)) {
      auto t = std::make_unique<TypeAnn>();
      t->is_func = true;
      expect(TokKind::LParen, "expected '(' after 'fn' in function type");
      if (!check(TokKind::RParen)) {
        while (true) {
          t->fn_params.push_back(parse_type_ann());
          if (!match(TokKind::Comma)) break;
          if (check(TokKind::RParen)) break;
        }
      }
      expect(TokKind::RParen, "expected ')' in function type");
      if (match(TokKind::Arrow)) t->fn_ret = parse_type_ann();
      return t;
    }
    if (match(TokKind::LBracket)) {
      auto t = std::make_unique<TypeAnn>();
      t->elem = parse_type_ann();
      expect(TokKind::RBracket, "expected ']' in type");
      return t;
    }
    if (match(TokKind::LBrace)) {
      auto t = std::make_unique<TypeAnn>();
      t->key = parse_type_ann();
      expect(TokKind::Colon, "expected ':' in dict type {K: V}");
      t->val = parse_type_ann();
      expect(TokKind::RBrace, "expected '}' in dict type");
      return t;
    }
    auto t = std::make_unique<TypeAnn>();
    t->name = expect(TokKind::Ident, "expected type name").value;
    while (match(TokKind::Dot)) {
      t->name += ".";
      t->name += expect(TokKind::Ident, "expected type name after '.'").value;
    }
    if (match(TokKind::LBracket)) {
      if (check(TokKind::RBracket))
        diag::fail(cur().line, cur().col, "empty type argument list '[]'");
      while (true) {
        t->type_args.push_back(parse_type_ann());
        if (!match(TokKind::Comma)) break;
        if (check(TokKind::RBracket)) break;
      }
      expect(TokKind::RBracket, "expected ']' after type arguments");
    }
    return t;
  }

  ExprPtr parse_primary() {
    int line = cur().line;
    if (match(TokKind::Fn)) {
      auto lam = std::make_unique<Lambda>();
      lam->line = line;
      expect(TokKind::LParen, "expected '(' after 'fn'");
      if (!check(TokKind::RParen)) {
        while (true) {
          Token pn = expect(TokKind::Ident, "expected parameter name");
          TypeAnnPtr ann;
          if (match(TokKind::Colon)) ann = parse_type_ann();
          lam->params.push_back({pn.value, std::move(ann), nullptr});
          if (!match(TokKind::Comma)) break;
          if (check(TokKind::RParen)) break;
        }
      }
      expect(TokKind::RParen, "expected ')' after lambda parameters");
      if (match(TokKind::Arrow)) lam->ret_ann = parse_type_ann();
      if (match(TokKind::FatArrow)) {
        auto ret = std::make_unique<Return>();
        ret->line = cur().line;
        ret->value = parse_expr();
        lam->body.push_back(std::move(ret));
      } else {
        skip_nl();
        lam->body = parse_block({TokKind::End});
        expect(TokKind::End, "expected 'end' to close fn");
      }
      return lam;
    }
    if (match(TokKind::True)) {
      auto e = std::make_unique<BoolLit>();
      e->line = line;
      e->value = true;
      return e;
    }
    if (match(TokKind::False)) {
      auto e = std::make_unique<BoolLit>();
      e->line = line;
      e->value = false;
      return e;
    }
    if (match(TokKind::Int)) {
      auto e = std::make_unique<IntLit>();
      e->line = line;
      e->value = std::stoll(tokens_[pos_ - 1].value);
      return e;
    }
    if (match(TokKind::Float)) {
      auto e = std::make_unique<FloatLit>();
      e->line = line;
      e->value = std::stod(tokens_[pos_ - 1].value);
      return e;
    }
    if (match(TokKind::String)) {
      auto e = std::make_unique<StringLit>();
      e->line = line;
      e->value = tokens_[pos_ - 1].value;
      return e;
    }
    if (match(TokKind::FString)) {
      const std::string& raw = tokens_[pos_ - 1].value;
      std::vector<ExprPtr> parts;
      std::string lit;
      size_t k = 0;
      auto flush_lit = [&]() {
        if (!lit.empty()) {
          auto s = std::make_unique<StringLit>();
          s->line = line;
          s->value = std::move(lit);
          lit.clear();
          parts.push_back(std::move(s));
        }
      };
      while (k < raw.size()) {
        if (raw[k] == '{') {
          if (k + 1 < raw.size() && raw[k + 1] == '{') {
            lit.push_back('{');
            k += 2;
            continue;
          }
          flush_lit();
          ++k;
          size_t start = k;
          int depth = 1;
          char in_quote = 0;
          while (k < raw.size() && depth > 0) {
            char ch = raw[k];
            if (in_quote) {
              if (ch == '\\' && k + 1 < raw.size()) {
                k += 2;
                continue;
              }
              if (ch == in_quote) in_quote = 0;
            } else {
              if (ch == '"' || ch == '\'')
                in_quote = ch;
              else if (ch == '{')
                ++depth;
              else if (ch == '}')
                --depth;
            }
            if (depth > 0) ++k;
          }
          if (depth != 0)
            diag::fail(line, 0, "unclosed '{' in f-string");
          std::string expr_src = raw.substr(start, k - start);
          ++k;  // consume '}'
          auto sub_toks = lex(expr_src);
          for (auto& st : sub_toks) st.line = line;
          Parser sub(std::move(sub_toks));
          ExprPtr inner = sub.parse_expr();
          if (!sub.at_end())
            diag::fail(line, 0, "unexpected trailing tokens in f-string expression");
          auto fn_nm = std::make_unique<Name>();
          fn_nm->line = line;
          fn_nm->id = "str";
          auto call = std::make_unique<Call>();
          call->line = line;
          call->func = std::move(fn_nm);
          call->args.push_back(std::move(inner));
          parts.push_back(std::move(call));
        } else if (raw[k] == '}') {
          if (k + 1 < raw.size() && raw[k + 1] == '}') {
            lit.push_back('}');
            k += 2;
            continue;
          }
          diag::fail(line, 0, "unmatched '}' in f-string");
        } else {
          lit.push_back(raw[k]);
          ++k;
        }
      }
      flush_lit();
      if (parts.empty()) {
        auto s = std::make_unique<StringLit>();
        s->line = line;
        s->value = "";
        return s;
      }
      ExprPtr acc = std::move(parts[0]);
      for (size_t pi = 1; pi < parts.size(); ++pi) {
        auto b = std::make_unique<BinOp>();
        b->line = line;
        b->op = "+";
        b->left = std::move(acc);
        b->right = std::move(parts[pi]);
        acc = std::move(b);
      }
      return acc;
    }
    if (match(TokKind::Ident)) {
      auto e = std::make_unique<Name>();
      e->line = line;
      e->id = tokens_[pos_ - 1].value;
      return e;
    }
    if (match(TokKind::LParen)) {
      ExprPtr e = parse_expr();
      expect(TokKind::RParen, "expected ')'");
      return e;
    }
    if (match(TokKind::LBracket)) {
      auto a = std::make_unique<ArrayLit>();
      a->line = line;
      if (!check(TokKind::RBracket)) {
        while (true) {
          a->elems.push_back(parse_expr());
          if (!match(TokKind::Comma)) break;
          if (check(TokKind::RBracket)) break;  // trailing comma
        }
      }
      expect(TokKind::RBracket, "expected ']'");
      return a;
    }
    if (match(TokKind::LBrace)) {
      auto d = std::make_unique<DictLit>();
      d->line = line;
      skip_nl();
      if (!check(TokKind::RBrace)) {
        while (true) {
          ExprPtr k = parse_expr();
          expect(TokKind::Colon, "expected ':' after dict key");
          ExprPtr v = parse_expr();
          d->entries.emplace_back(std::move(k), std::move(v));
          skip_nl();
          if (!match(TokKind::Comma)) break;
          skip_nl();
          if (check(TokKind::RBrace)) break;  // trailing comma
        }
      }
      expect(TokKind::RBrace, "expected '}' to close dict literal");
      return d;
    }
    diag::fail(cur().line, cur().col, "expected expression");
  }
};

}  // namespace

Program parse(const std::string& source) {
  return Parser(lex(source)).parse();
}