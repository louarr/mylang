#pragma once
#include "types.hpp"
#include <string>
#include <vector>

struct RawCallSpec {
  const char* name;
  TypeKind ret;
  std::vector<TypeKind> params;  // C arguments after the function pointer
};

inline const std::vector<RawCallSpec>& raw_call_specs() {
  static const std::vector<RawCallSpec> k = {
      {"raw_call0", TypeKind::Int, {}},
      {"raw_call0v", TypeKind::Void, {}},
      {"raw_call0p", TypeKind::Ptr, {}},
      {"raw_call1", TypeKind::Int, {TypeKind::Int}},
      {"raw_call1f", TypeKind::Float, {TypeKind::Float}},
      {"raw_call1s", TypeKind::Int, {TypeKind::String}},
      {"raw_call1p", TypeKind::Ptr, {TypeKind::Usize}},
      {"raw_call1pp", TypeKind::Ptr, {TypeKind::Ptr}},
      {"raw_call1v", TypeKind::Void, {TypeKind::Ptr}},
      {"raw_call2", TypeKind::Int, {TypeKind::Int, TypeKind::Int}},
      {"raw_call2pp", TypeKind::Int, {TypeKind::Ptr, TypeKind::Ptr}},
      {"raw_call2pi", TypeKind::Int, {TypeKind::Ptr, TypeKind::Int}},
      {"raw_call2ip", TypeKind::Int, {TypeKind::Int, TypeKind::Ptr}},
      {"raw_call2ss", TypeKind::Int, {TypeKind::String, TypeKind::String}},
      {"raw_call2sp", TypeKind::Int, {TypeKind::String, TypeKind::Ptr}},
      {"raw_call2ff", TypeKind::Float, {TypeKind::Float, TypeKind::Float}},
      {"raw_call3", TypeKind::Int, {TypeKind::Int, TypeKind::Int, TypeKind::Int}},
      {"raw_call3ppi", TypeKind::Ptr, {TypeKind::Ptr, TypeKind::Ptr, TypeKind::Usize}},
      {"raw_call3ipi", TypeKind::Int, {TypeKind::Int, TypeKind::Ptr, TypeKind::Int}},
      {"raw_call4", TypeKind::Int, {TypeKind::Int, TypeKind::Int, TypeKind::Int, TypeKind::Int}},
      {"raw_call4isss", TypeKind::Int, {TypeKind::Int, TypeKind::String, TypeKind::String, TypeKind::Int}},
  };
  return k;
}

inline const RawCallSpec* find_raw_call_spec(const std::string& name) {
  for (const auto& s : raw_call_specs()) {
    if (name == s.name) return &s;
  }
  return nullptr;
}
