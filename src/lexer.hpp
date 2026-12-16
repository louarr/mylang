#pragma once
#include "token.hpp"
#include <string>
#include <vector>

std::vector<Token> lex(const std::string& source);
size_t scan_fstring_expr_end(const std::string& src, size_t start_after_lbrace);