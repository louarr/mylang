cmake_minimum_required(VERSION 3.20)
project(mylang LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(mylangc
  src/main.cpp
  src/lexer.cpp
  src/parser.cpp
  src/monomorph.cpp
  src/types.cpp
  src/codegen.cpp
  src/driver.cpp
  src/llvm_verify.cpp
)

target_include_directories(mylangc PRIVATE src)

target_compile_definitions(mylangc PRIVATE
  MYLANG_RT_C="${CMAKE_SOURCE_DIR}/src/runtime/mylang_rt.c")

if(MSVC)
  target_compile_options(mylangc PRIVATE /W4)
else()
  target_compile_options(mylangc PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()

if(WIN32)
  set(MYLANG_RUN_GOLDEN
      powershell -NoProfile -ExecutionPolicy Bypass
      -File ${CMAKE_SOURCE_DIR}/tests/run_golden.ps1)
  set(MYLANG_EXPECT_FAIL
      powershell -NoProfile -ExecutionPolicy Bypass
      -File ${CMAKE_SOURCE_DIR}/tests/expect_fail.ps1)
  set(MYLANG_EXPECT_FAIL_CARET
      powershell -NoProfile -ExecutionPolicy Bypass
      -File ${CMAKE_SOURCE_DIR}/tests/expect_fail_caret.ps1)
  set(MYLANG_FEATURES_OUT ${CMAKE_BINARY_DIR}/features.exe)
else()
  set(MYLANG_RUN_GOLDEN
      sh ${CMAKE_SOURCE_DIR}/tests/run_golden.sh)
  set(MYLANG_EXPECT_FAIL
      sh ${CMAKE_SOURCE_DIR}/tests/expect_fail.sh)
  set(MYLANG_EXPECT_FAIL_CARET
      sh ${CMAKE_SOURCE_DIR}/tests/expect_fail_caret.sh)
  set(MYLANG_FEATURES_OUT ${CMAKE_BINARY_DIR}/features)
endif()

function(mylang_golden name source expected)
  add_test(
    NAME ${name}
    COMMAND ${MYLANG_RUN_GOLDEN}
            $<TARGET_FILE:mylangc>
            ${CMAKE_SOURCE_DIR}/${source}
            ${CMAKE_SOURCE_DIR}/${expected}
  )
endfunction()

mylang_golden(hello examples/hello.myl tests/golden/hello.out)
mylang_golden(factorial examples/factorial.myl tests/golden/factorial.out)
mylang_golden(array_for examples/array_for.myl tests/golden/array_for.out)
mylang_golden(structs examples/structs.myl tests/golden/structs.out)
mylang_golden(struct_array examples/struct_array.myl tests/golden/struct_array.out)
mylang_golden(struct_lvalue examples/struct_lvalue.myl tests/golden/struct_lvalue.out)
mylang_golden(annotations examples/annotations.myl tests/golden/annotations.out)
mylang_golden(import_demo examples/import_demo.myl tests/golden/import_demo.out)
mylang_golden(ffi_puts examples/ffi_puts.myl tests/golden/ffi_puts.out)
mylang_golden(ffi_dynamic examples/ffi_dynamic.myl tests/golden/ffi_dynamic.out)
mylang_golden(ffi_import_stubs examples/ffi_import_stubs.myl tests/golden/ffi_import_stubs.out)
mylang_golden(array_ptr examples/array_ptr.myl tests/golden/array_ptr.out)
mylang_golden(ffi_dlsym_miss examples/ffi_dlsym_miss.myl tests/golden/ffi_dlsym_miss.out)
mylang_golden(ffi_libm examples/ffi_libm.myl tests/golden/ffi_libm.out)
mylang_golden(ffi_heap examples/ffi_heap.myl tests/golden/ffi_heap.out)
mylang_golden(ffi_malloc_dyn examples/ffi_malloc_dyn.myl tests/golden/ffi_malloc_dyn.out)
mylang_golden(ffi_ptr_cast examples/ffi_ptr_cast.myl tests/golden/ffi_ptr_cast.out)
mylang_golden(ffi_strcmp_dyn examples/ffi_strcmp_dyn.myl tests/golden/ffi_strcmp_dyn.out)
mylang_golden(ffi_mem_rw examples/ffi_mem_rw.myl tests/golden/ffi_mem_rw.out)
mylang_golden(ffi_bool_ret examples/ffi_bool_ret.myl tests/golden/ffi_bool_ret.out)
mylang_golden(usize_ops examples/usize_ops.myl tests/golden/usize_ops.out)
mylang_golden(ffi_ergonomics examples/ffi_ergonomics.myl tests/golden/ffi_ergonomics.out)
mylang_golden(ffi_addr_of examples/ffi_addr_of.myl tests/golden/ffi_addr_of.out)
mylang_golden(ffi_qsort_cb examples/ffi_qsort_cb.myl tests/golden/ffi_qsort_cb.out)
mylang_golden(ffi_variadic examples/ffi_variadic.myl tests/golden/ffi_variadic.out)
mylang_golden(ffi_defer examples/ffi_defer.myl tests/golden/ffi_defer.out)
mylang_golden(ffi_dyn_typed examples/ffi_dyn_typed.myl tests/golden/ffi_dyn_typed.out)
mylang_golden(ffi_file_io examples/ffi_file_io.myl tests/golden/ffi_file_io.out)
mylang_golden(u8_and_io_result examples/u8_and_io_result.myl tests/golden/u8_and_io_result.out)
mylang_golden(enum_match examples/enum_match.myl tests/golden/enum_match.out)
mylang_golden(slice_splice examples/slice_splice.myl tests/golden/slice_splice.out)
mylang_golden(dict_demo examples/dict_demo.myl tests/golden/dict_demo.out)
mylang_golden(json_demo examples/json_demo.myl tests/golden/json_demo.out)
mylang_golden(ergonomics_const_bits examples/ergonomics_const_bits.myl tests/golden/ergonomics_const_bits.out)
mylang_golden(scripting_demo examples/scripting_demo.myl tests/golden/scripting_demo.out)
mylang_golden(methods_and_try examples/methods_and_try.myl tests/golden/methods_and_try.out)
mylang_golden(memory_arena examples/memory_arena.myl tests/golden/memory_arena.out)
mylang_golden(generics_demo examples/generics_demo.myl tests/golden/generics_demo.out)
mylang_golden(closures_demo examples/closures_demo.myl tests/golden/closures_demo.out)
mylang_golden(path_demo examples/path_demo.myl tests/golden/path_demo.out)
mylang_golden(args_demo examples/args_demo.myl tests/golden/args_demo.out)
mylang_golden(os_sys_demo examples/os_sys_demo.myl tests/golden/os_sys_demo.out)
mylang_golden(toml_demo examples/toml_demo.myl tests/golden/toml_demo.out)
mylang_golden(time_demo examples/time_demo.myl tests/golden/time_demo.out)
mylang_golden(http_demo examples/http_demo.myl tests/golden/http_demo.out)
mylang_golden(process_demo examples/process_demo.myl tests/golden/process_demo.out)
mylang_golden(regex_demo examples/regex_demo.myl tests/golden/regex_demo.out)
mylang_golden(log_demo examples/log_demo.myl tests/golden/log_demo.out)
mylang_golden(crypto_demo examples/crypto_demo.myl tests/golden/crypto_demo.out)
mylang_golden(test_demo examples/test_demo.myl tests/golden/test_demo.out)
mylang_golden(csv_demo examples/csv_demo.myl tests/golden/csv_demo.out)
mylang_golden(named_args_demo examples/named_args_demo.myl tests/golden/named_args_demo.out)
mylang_golden(default_params_demo examples/default_params_demo.myl tests/golden/default_params_demo.out)
mylang_golden(gui_demo examples/gui_demo.myl tests/golden/gui_demo.out)
if(WIN32)
  mylang_golden(ffi_kernel32 examples/ffi_kernel32.myl tests/golden/ffi_kernel32.out)
  mylang_golden(ffi_win32_window examples/ffi_win32_window.myl tests/golden/ffi_win32_window.out)
  add_test(
    NAME build_win32_hello_window
    COMMAND $<TARGET_FILE:mylangc> build ${CMAKE_SOURCE_DIR}/examples/win32_hello_window.myl
            -o ${CMAKE_BINARY_DIR}/win32_hello_window${CMAKE_EXECUTABLE_SUFFIX}
  )
endif()

add_test(
  NAME compile_fail_reserved_extern
  COMMAND ${MYLANG_EXPECT_FAIL}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_extern_reserved.myl
)
add_test(
  NAME compile_fail_reserved_extern_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_extern_reserved.myl
)
add_test(
  NAME compile_fail_type_mismatch_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_type_mismatch.myl
)
add_test(
  NAME compile_fail_extern_malloc_sig_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_extern_malloc_sig.myl
)
add_test(
  NAME compile_fail_extern_empty_as_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_extern_empty_as.myl
)
add_test(
  NAME compile_fail_import_err_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_import_err.myl
)
add_test(
  NAME compile_fail_addr_of_rvalue_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_addr_of_rvalue.myl
)
add_test(
  NAME compile_fail_sizeof_expr_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_sizeof_expr.myl
)
add_test(
  NAME compile_fail_variadic_non_extern_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_variadic_non_extern.myl
)
add_test(
  NAME compile_fail_fn_ptr_var_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_fn_ptr_var.myl
)
add_test(
  NAME compile_fail_defer_return_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_defer_return.myl
)
add_test(
  NAME compile_fail_extern_dyn_as_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_extern_dyn_as.myl
)
add_test(
  NAME compile_fail_match_nonexhaustive_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_match_nonexhaustive.myl
)
add_test(
  NAME compile_fail_const_assign_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_const_assign.myl
)
add_test(
  NAME compile_fail_try_non_result_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_try_non_result.myl
)
add_test(
  NAME compile_fail_generic_arity_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_generic_arity.myl
)
add_test(
  NAME compile_fail_closure_call_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_closure_call.myl
)
add_test(
  NAME compile_fail_named_arg_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_named_arg.myl
)
add_test(
  NAME compile_fail_default_order_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/examples/bad_default_order.myl
)

add_test(
  NAME check_hello
  COMMAND $<TARGET_FILE:mylangc> check ${CMAKE_SOURCE_DIR}/examples/hello.myl
)
add_test(
  NAME features_build
  COMMAND $<TARGET_FILE:mylangc> build ${CMAKE_SOURCE_DIR}/examples/features.myl
          -o ${MYLANG_FEATURES_OUT}
)
add_test(
  NAME build_ffi_puts
  COMMAND $<TARGET_FILE:mylangc> build ${CMAKE_SOURCE_DIR}/examples/ffi_puts.myl
          -o ${CMAKE_BINARY_DIR}/ffi_puts_test${CMAKE_EXECUTABLE_SUFFIX}
)
add_test(
  NAME build_gui_counter
  COMMAND $<TARGET_FILE:mylangc> build ${CMAKE_SOURCE_DIR}/examples/gui_counter.myl
          -o ${CMAKE_BINARY_DIR}/gui_counter_test${CMAKE_EXECUTABLE_SUFFIX}
)