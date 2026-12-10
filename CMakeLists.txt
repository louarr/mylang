cmake_minimum_required(VERSION 3.20)
project(mylang LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(mylangc
  src/main.cpp
  src/lexer.cpp
  src/parser.cpp
  src/types.cpp
  src/codegen.cpp
  src/driver.cpp
)

target_include_directories(mylangc PRIVATE src)

if(MSVC)
  target_compile_options(mylangc PRIVATE /W4)
else()
  target_compile_options(mylangc PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()
add_test(NAME hello COMMAND mylangc build ${CMAKE_SOURCE_DIR}/examples/hello.myl -o ${CMAKE_BINARY_DIR}/hello.exe)
add_test(NAME factorial COMMAND mylangc build ${CMAKE_SOURCE_DIR}/examples/factorial.myl -o ${CMAKE_BINARY_DIR}/factorial.exe)
add_test(NAME features COMMAND mylangc build ${CMAKE_SOURCE_DIR}/examples/features.myl -o ${CMAKE_BINARY_DIR}/features.exe)