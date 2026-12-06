cmake_minimum_required(VERSION 3.20)
project(king_chess_server VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(KC_WARNINGS_AS_ERRORS "Treat warnings as errors" ON)
option(KC_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(KC_BUILD_TESTS "Build the test suite" ON)
option(KC_LTO "Enable link-time optimisation in Release" ON)

find_package(Threads REQUIRED)

add_compile_options(-Wall -Wextra -Wpedantic)
if(KC_WARNINGS_AS_ERRORS)
  add_compile_options(-Werror)
endif()
if(KC_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=address,undefined)
endif()
if(KC_LTO AND CMAKE_BUILD_TYPE STREQUAL "Release")
  include(CheckIPOSupported)
  check_ipo_supported(RESULT kc_ipo_ok OUTPUT kc_ipo_msg)
  if(kc_ipo_ok)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
  endif()
endif()

# One static library per architectural layer. The link graph mirrors the dependency rule:
#   util <- domain <- application <- infrastructure, transport <- bootstrap
# (tools/check_layers.py additionally checks the #include directives; it runs as a test.)
function(kc_layer name)
  file(GLOB_RECURSE sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/${name}/*.cpp)
  add_library(kc_${name} STATIC ${sources})
  target_include_directories(kc_${name} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
endfunction()

kc_layer(util)
kc_layer(domain)
kc_layer(application)
kc_layer(infrastructure)
kc_layer(transport)

target_link_libraries(kc_domain PUBLIC kc_util)
target_link_libraries(kc_application PUBLIC kc_domain)
target_link_libraries(kc_infrastructure PUBLIC kc_application Threads::Threads)
target_link_libraries(kc_transport PUBLIC kc_application)   # transport never links infrastructure

add_executable(king-chess-server src/bootstrap/main.cpp)
target_link_libraries(king-chess-server PRIVATE kc_transport kc_infrastructure kc_application kc_domain kc_util Threads::Threads)
install(TARGETS king-chess-server RUNTIME DESTINATION bin)

if(KC_BUILD_TESTS)
  enable_testing()
  add_executable(fake_uci_engine tests/fake_uci_engine.cpp)
  target_link_libraries(fake_uci_engine PRIVATE kc_domain kc_util)

  foreach(t domain engine room protocol util transport accounts)
    add_executable(test_${t} tests/test_${t}.cpp)
    target_include_directories(test_${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_compile_options(test_${t} PRIVATE -Wno-maybe-uninitialized)   # GCC false positive on std::variant temporaries
    target_link_libraries(test_${t} PRIVATE kc_transport kc_infrastructure kc_application kc_domain kc_util Threads::Threads)
    add_test(NAME ${t} COMMAND test_${t})
    set_tests_properties(${t} PROPERTIES ENVIRONMENT
      "KC_FAKE_ENGINE=$<TARGET_FILE:fake_uci_engine>;KC_FIXTURES=${CMAKE_CURRENT_SOURCE_DIR}/../protocol/fixtures")
  endforeach()

  add_test(NAME layers COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_layers.py)
  add_test(NAME e2e COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/e2e/test_e2e.py)
  set_tests_properties(e2e PROPERTIES ENVIRONMENT
    "KC_SERVER_BIN=$<TARGET_FILE:king-chess-server>;KC_FAKE_ENGINE_BIN=$<TARGET_FILE:fake_uci_engine>"
    TIMEOUT 300)
endif()
