cmake_minimum_required(VERSION 3.20)

project(file_backed_kv_store VERSION 1.0.0 LANGUAGES CXX)

option(KVSTORE_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(KVSTORE_BUILD_TESTS "Build the test suite" ON)

add_library(kvstore_core
  src/crc32.cpp
  src/record.cpp
  src/store.cpp
)
target_include_directories(kvstore_core
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_features(kvstore_core PUBLIC cxx_std_20)

add_executable(kvstore src/main.cpp)
target_link_libraries(kvstore PRIVATE kvstore_core)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set(KVSTORE_WARNING_FLAGS -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
  target_compile_options(kvstore_core PRIVATE ${KVSTORE_WARNING_FLAGS})
  target_compile_options(kvstore PRIVATE ${KVSTORE_WARNING_FLAGS})

  if(KVSTORE_ENABLE_SANITIZERS)
    set(KVSTORE_SANITIZER_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(kvstore_core PUBLIC ${KVSTORE_SANITIZER_FLAGS})
    target_link_options(kvstore_core PUBLIC -fsanitize=address,undefined)
  endif()
endif()

include(CTest)
if(BUILD_TESTING AND KVSTORE_BUILD_TESTS)
  add_executable(kvstore_unit_tests tests/unit_tests.cpp)
  target_link_libraries(kvstore_unit_tests PRIVATE kvstore_core)
  target_include_directories(kvstore_unit_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_features(kvstore_unit_tests PRIVATE cxx_std_20)

  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(kvstore_unit_tests PRIVATE ${KVSTORE_WARNING_FLAGS})
  endif()

  add_test(NAME kvstore_unit COMMAND kvstore_unit_tests)

  find_program(BASH_PROGRAM bash REQUIRED)
  add_test(
    NAME integration_cli
    COMMAND "${BASH_PROGRAM}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_cli.sh"
            "$<TARGET_FILE:kvstore>"
            "${CMAKE_CURRENT_BINARY_DIR}/integration-output"
  )
  set_tests_properties(integration_cli PROPERTIES TIMEOUT 30)
endif()

install(TARGETS kvstore RUNTIME DESTINATION bin)
