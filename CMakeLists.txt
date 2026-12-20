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
  src/lsp.cpp
)

target_include_directories(mylangc PRIVATE src)

target_compile_definitions(mylangc PRIVATE
  MYLANG_RT_C="${CMAKE_SOURCE_DIR}/src/runtime/mylang_rt.c"
  MYLANG_LIB_DIR="${CMAKE_SOURCE_DIR}/lib"
)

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
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND ${MYLANG_RUN_GOLDEN}
            $<TARGET_FILE:mylangc>
            ${CMAKE_SOURCE_DIR}/${source}
            ${CMAKE_SOURCE_DIR}/${expected}
  )
endfunction()

mylang_golden(hello examples/hello.myl tests/golden/hello.out)
mylang_golden(factorial examples/factorial.myl tests/golden/factorial.out)
mylang_golden(array_for tests/golden/array_for.myl tests/golden/array_for.out)
mylang_golden(structs tests/golden/structs.myl tests/golden/structs.out)
mylang_golden(struct_array tests/golden/struct_array.myl tests/golden/struct_array.out)
mylang_golden(struct_lvalue tests/golden/struct_lvalue.myl tests/golden/struct_lvalue.out)
mylang_golden(annotations tests/golden/annotations.myl tests/golden/annotations.out)
mylang_golden(import_demo tests/golden/import_demo.myl tests/golden/import_demo.out)
mylang_golden(ffi_puts tests/golden/ffi_puts.myl tests/golden/ffi_puts.out)
mylang_golden(ffi_dynamic tests/golden/ffi_dynamic.myl tests/golden/ffi_dynamic.out)
mylang_golden(ffi_import_stubs tests/golden/ffi_import_stubs.myl tests/golden/ffi_import_stubs.out)
mylang_golden(array_ptr tests/golden/array_ptr.myl tests/golden/array_ptr.out)
mylang_golden(ffi_dlsym_miss tests/golden/ffi_dlsym_miss.myl tests/golden/ffi_dlsym_miss.out)
mylang_golden(ffi_libm tests/golden/ffi_libm.myl tests/golden/ffi_libm.out)
mylang_golden(ffi_heap tests/golden/ffi_heap.myl tests/golden/ffi_heap.out)
mylang_golden(ffi_malloc_dyn tests/golden/ffi_malloc_dyn.myl tests/golden/ffi_malloc_dyn.out)
mylang_golden(ffi_ptr_cast tests/golden/ffi_ptr_cast.myl tests/golden/ffi_ptr_cast.out)
mylang_golden(ffi_strcmp_dyn tests/golden/ffi_strcmp_dyn.myl tests/golden/ffi_strcmp_dyn.out)
mylang_golden(ffi_mem_rw tests/golden/ffi_mem_rw.myl tests/golden/ffi_mem_rw.out)
mylang_golden(ffi_bool_ret tests/golden/ffi_bool_ret.myl tests/golden/ffi_bool_ret.out)
mylang_golden(usize_ops tests/golden/usize_ops.myl tests/golden/usize_ops.out)
mylang_golden(ffi_ergonomics tests/golden/ffi_ergonomics.myl tests/golden/ffi_ergonomics.out)
mylang_golden(ffi_addr_of tests/golden/ffi_addr_of.myl tests/golden/ffi_addr_of.out)
mylang_golden(ffi_qsort_cb tests/golden/ffi_qsort_cb.myl tests/golden/ffi_qsort_cb.out)
mylang_golden(ffi_variadic tests/golden/ffi_variadic.myl tests/golden/ffi_variadic.out)
mylang_golden(ffi_defer tests/golden/ffi_defer.myl tests/golden/ffi_defer.out)
mylang_golden(ffi_dyn_typed tests/golden/ffi_dyn_typed.myl tests/golden/ffi_dyn_typed.out)
mylang_golden(ffi_file_io tests/golden/ffi_file_io.myl tests/golden/ffi_file_io.out)
mylang_golden(u8_and_io_result tests/golden/u8_and_io_result.myl tests/golden/u8_and_io_result.out)
mylang_golden(enum_match tests/golden/enum_match.myl tests/golden/enum_match.out)
mylang_golden(slice_splice tests/golden/slice_splice.myl tests/golden/slice_splice.out)
mylang_golden(dict_demo tests/golden/dict_demo.myl tests/golden/dict_demo.out)
mylang_golden(json_demo tests/golden/json_demo.myl tests/golden/json_demo.out)
mylang_golden(ergonomics_const_bits tests/golden/ergonomics_const_bits.myl tests/golden/ergonomics_const_bits.out)
mylang_golden(scripting_demo tests/golden/scripting_demo.myl tests/golden/scripting_demo.out)
mylang_golden(methods_and_try tests/golden/methods_and_try.myl tests/golden/methods_and_try.out)
mylang_golden(memory_arena tests/golden/memory_arena.myl tests/golden/memory_arena.out)
mylang_golden(generics_demo tests/golden/generics_demo.myl tests/golden/generics_demo.out)
mylang_golden(closures_demo tests/golden/closures_demo.myl tests/golden/closures_demo.out)
mylang_golden(path_demo tests/golden/path_demo.myl tests/golden/path_demo.out)
mylang_golden(str_demo tests/golden/str_demo.myl tests/golden/str_demo.out)
mylang_golden(args_demo tests/golden/args_demo.myl tests/golden/args_demo.out)
mylang_golden(os_sys_demo tests/golden/os_sys_demo.myl tests/golden/os_sys_demo.out)
mylang_golden(toml_demo tests/golden/toml_demo.myl tests/golden/toml_demo.out)
mylang_golden(time_demo tests/golden/time_demo.myl tests/golden/time_demo.out)
mylang_golden(http_demo tests/golden/http_demo.myl tests/golden/http_demo.out)
mylang_golden(process_demo tests/golden/process_demo.myl tests/golden/process_demo.out)
mylang_golden(regex_demo tests/golden/regex_demo.myl tests/golden/regex_demo.out)
mylang_golden(log_demo tests/golden/log_demo.myl tests/golden/log_demo.out)
mylang_golden(crypto_demo tests/golden/crypto_demo.myl tests/golden/crypto_demo.out)
mylang_golden(test_demo tests/golden/test_demo.myl tests/golden/test_demo.out)
mylang_golden(csv_demo tests/golden/csv_demo.myl tests/golden/csv_demo.out)
mylang_golden(named_args_demo tests/golden/named_args_demo.myl tests/golden/named_args_demo.out)
mylang_golden(default_params_demo tests/golden/default_params_demo.myl tests/golden/default_params_demo.out)
mylang_golden(gui_demo tests/golden/gui_demo.myl tests/golden/gui_demo.out)
mylang_golden(thread_demo tests/golden/thread_demo.myl tests/golden/thread_demo.out)
mylang_golden(plot_demo tests/golden/plot_demo.myl tests/golden/plot_demo.out)
mylang_golden(html_demo tests/golden/html_demo.myl tests/golden/html_demo.out)
mylang_golden(soup_demo tests/golden/soup_demo.myl tests/golden/soup_demo.out)
mylang_golden(zip_demo tests/golden/zip_demo.myl tests/golden/zip_demo.out)
mylang_golden(ffi_v74_demo tests/golden/ffi_v74_demo.myl tests/golden/ffi_v74_demo.out)
mylang_golden(v77_ergonomics_demo tests/golden/v77_ergonomics_demo.myl tests/golden/v77_ergonomics_demo.out)
mylang_golden(string_literals_demo tests/golden/string_literals_demo.myl tests/golden/string_literals_demo.out)
mylang_golden(impl_block_demo tests/golden/impl_block_demo.myl tests/golden/impl_block_demo.out)
mylang_golden(webview_demo tests/golden/webview_demo.myl tests/golden/webview_demo.out)
mylang_golden(gui_custom_demo tests/golden/gui_custom_demo.myl tests/golden/gui_custom_demo.out)
mylang_golden(mime_basic tests/golden/mime_basic.myl tests/golden/mime_basic.out)
mylang_golden(smtp_basic tests/golden/smtp_basic.myl tests/golden/smtp_basic.out)
mylang_golden(imap_basic tests/golden/imap_basic.myl tests/golden/imap_basic.out)
mylang_golden(mail_basic tests/golden/mail_basic.myl tests/golden/mail_basic.out)
mylang_golden(tar_basic tests/golden/tar_basic.myl tests/golden/tar_basic.out)
mylang_golden(alloc_basic tests/golden/alloc_basic.myl tests/golden/alloc_basic.out)
mylang_golden(bin_basic tests/golden/bin_basic.myl tests/golden/bin_basic.out)
mylang_golden(bits_basic tests/golden/bits_basic.myl tests/golden/bits_basic.out)
mylang_golden(datetime_format tests/golden/datetime_format.myl tests/golden/datetime_format.out)
mylang_golden(fstring_quotes tests/golden/fstring_quotes.myl tests/golden/fstring_quotes.out)
mylang_golden(http_server_demo tests/golden/http_server_demo.myl tests/golden/http_server_demo.out)
mylang_golden(md_demo tests/golden/md_demo.myl tests/golden/md_demo.out)
mylang_golden(mmap_basic tests/golden/mmap_basic.myl tests/golden/mmap_basic.out)
mylang_golden(net_tcp tests/golden/net_tcp.myl tests/golden/net_tcp.out)
mylang_golden(ringbuf_basic tests/golden/ringbuf_basic.myl tests/golden/ringbuf_basic.out)
mylang_golden(sqlite_demo tests/golden/sqlite_demo.myl tests/golden/sqlite_demo.out)
mylang_golden(term_demo tests/golden/term_demo.myl tests/golden/term_demo.out)
mylang_golden(ws_basic tests/golden/ws_basic.myl tests/golden/ws_basic.out)
mylang_golden(xlsx_demo tests/golden/xlsx_demo.myl tests/golden/xlsx_demo.out)
mylang_golden(xml_basic tests/golden/xml_basic.myl tests/golden/xml_basic.out)
mylang_golden(yaml_basic tests/golden/yaml_basic.myl tests/golden/yaml_basic.out)
if(WIN32)
  mylang_golden(gui_tray_clip_drop tests/golden/gui_tray_clip_drop.myl tests/golden/gui_tray_clip_drop.out)
  mylang_golden(ffi_kernel32 tests/golden/ffi_kernel32.myl tests/golden/ffi_kernel32.out)
  mylang_golden(ffi_win32_window tests/golden/ffi_win32_window.myl tests/golden/ffi_win32_window.out)
  add_test(
    NAME build_win32_hello_window
    COMMAND $<TARGET_FILE:mylangc> build ${CMAKE_SOURCE_DIR}/examples/win32_hello_window.myl
            -o ${CMAKE_BINARY_DIR}/win32_hello_window${CMAKE_EXECUTABLE_SUFFIX}
  )
endif()

add_test(
  NAME compile_fail_gui_widget_type
  COMMAND ${MYLANG_EXPECT_FAIL}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_gui_widget_type.myl
)
add_test(
  NAME compile_fail_reserved_extern
  COMMAND ${MYLANG_EXPECT_FAIL}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_extern_reserved.myl
)
add_test(
  NAME compile_fail_reserved_extern_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_extern_reserved.myl
)
add_test(
  NAME compile_fail_type_mismatch_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_type_mismatch.myl
)
add_test(
  NAME compile_fail_extern_malloc_sig_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_extern_malloc_sig.myl
)
add_test(
  NAME compile_fail_extern_empty_as_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_extern_empty_as.myl
)
add_test(
  NAME compile_fail_import_err_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_import_err.myl
)
add_test(
  NAME compile_fail_addr_of_rvalue_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_addr_of_rvalue.myl
)
add_test(
  NAME compile_fail_sizeof_expr_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_sizeof_expr.myl
)
add_test(
  NAME compile_fail_variadic_non_extern_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_variadic_non_extern.myl
)
add_test(
  NAME compile_fail_fn_ptr_var_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_fn_ptr_var.myl
)
add_test(
  NAME compile_fail_defer_return_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_defer_return.myl
)
add_test(
  NAME compile_fail_extern_dyn_as_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_extern_dyn_as.myl
)
add_test(
  NAME compile_fail_match_nonexhaustive_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_match_nonexhaustive.myl
)
add_test(
  NAME compile_fail_const_assign_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_const_assign.myl
)
add_test(
  NAME compile_fail_try_non_result_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_try_non_result.myl
)
add_test(
  NAME compile_fail_generic_arity_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_generic_arity.myl
)
add_test(
  NAME compile_fail_closure_call_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_closure_call.myl
)
add_test(
  NAME compile_fail_named_arg_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_named_arg.myl
)
add_test(
  NAME compile_fail_default_order_caret
  COMMAND ${MYLANG_EXPECT_FAIL_CARET}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_default_order.myl
)
add_test(
  NAME compile_fail_mut_non_lval
  COMMAND ${MYLANG_EXPECT_FAIL}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_mut_non_lval.myl
)
add_test(
  NAME compile_fail_interface_bound
  COMMAND ${MYLANG_EXPECT_FAIL}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_interface_bound.myl
)
add_test(
  NAME compile_fail_selective_import
  COMMAND ${MYLANG_EXPECT_FAIL}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_selective_import.myl
)
add_test(
  NAME compile_fail_string_escape
  COMMAND ${MYLANG_EXPECT_FAIL}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_string_escape.myl
)
add_test(
  NAME compile_fail_impl_interface
  COMMAND ${MYLANG_EXPECT_FAIL}
          $<TARGET_FILE:mylangc>
          ${CMAKE_SOURCE_DIR}/tests/fail/bad_impl_interface.myl
)
add_test(
  NAME run_with_args
  COMMAND $<TARGET_FILE:mylangc> run ${CMAKE_SOURCE_DIR}/examples/help_viewer.myl
          -- --headless --dir ${CMAKE_SOURCE_DIR}/docs/help --topic gui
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
  COMMAND $<TARGET_FILE:mylangc> build ${CMAKE_SOURCE_DIR}/tests/golden/ffi_puts.myl
          -o ${CMAKE_BINARY_DIR}/ffi_puts_test${CMAKE_EXECUTABLE_SUFFIX}
)
add_test(
  NAME build_gui_counter
  COMMAND $<TARGET_FILE:mylangc> build --gui ${CMAKE_SOURCE_DIR}/examples/gui_counter.myl
          -o ${CMAKE_BINARY_DIR}/gui_counter_test${CMAKE_EXECUTABLE_SUFFIX}
)
add_test(
  NAME build_gui_showcase
  COMMAND $<TARGET_FILE:mylangc> build --gui ${CMAKE_SOURCE_DIR}/examples/gui_showcase.myl
          -o ${CMAKE_BINARY_DIR}/gui_showcase_test${CMAKE_EXECUTABLE_SUFFIX}
)
add_test(
  NAME build_gui_explorer
  COMMAND $<TARGET_FILE:mylangc> build --gui ${CMAKE_SOURCE_DIR}/examples/gui_explorer.myl
          -o ${CMAKE_BINARY_DIR}/gui_explorer_test${CMAKE_EXECUTABLE_SUFFIX}
)
add_test(
  NAME build_help_viewer
  COMMAND $<TARGET_FILE:mylangc> build --gui ${CMAKE_SOURCE_DIR}/examples/help_viewer.myl
          -o ${CMAKE_BINARY_DIR}/help_viewer_test${CMAKE_EXECUTABLE_SUFFIX}
)
add_test(
  NAME build_webview_hello
  COMMAND $<TARGET_FILE:mylangc> build --gui ${CMAKE_SOURCE_DIR}/examples/webview_hello.myl
          -o ${CMAKE_BINARY_DIR}/webview_hello_test${CMAKE_EXECUTABLE_SUFFIX}
)
add_test(
  NAME build_webview_gui_embedded
  COMMAND $<TARGET_FILE:mylangc> build --gui ${CMAKE_SOURCE_DIR}/examples/webview_gui_embedded.myl
          -o ${CMAKE_BINARY_DIR}/webview_gui_embedded_test${CMAKE_EXECUTABLE_SUFFIX}
)
add_test(
  NAME build_gui_custom_control
  COMMAND $<TARGET_FILE:mylangc> build --gui ${CMAKE_SOURCE_DIR}/examples/gui_custom_control.myl
          -o ${CMAKE_BINARY_DIR}/gui_custom_control_test${CMAKE_EXECUTABLE_SUFFIX}
)
add_test(
  NAME build_gui_custom_paint
  COMMAND $<TARGET_FILE:mylangc> build --gui ${CMAKE_SOURCE_DIR}/examples/gui_custom_paint.myl
          -o ${CMAKE_BINARY_DIR}/gui_custom_paint_test${CMAKE_EXECUTABLE_SUFFIX}
)
add_test(
  NAME build_gui_custom_showcase
  COMMAND $<TARGET_FILE:mylangc> build --gui ${CMAKE_SOURCE_DIR}/examples/gui_custom_showcase.myl
          -o ${CMAKE_BINARY_DIR}/gui_custom_showcase_test${CMAKE_EXECUTABLE_SUFFIX}
)
add_test(
  NAME build_mylang_editor
  COMMAND $<TARGET_FILE:mylangc> build --gui ${CMAKE_SOURCE_DIR}/examples/mylang_editor.myl
          -o ${CMAKE_BINARY_DIR}/mylang_editor_test${CMAKE_EXECUTABLE_SUFFIX}
)
