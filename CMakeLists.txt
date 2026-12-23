cmake_minimum_required(VERSION 3.16)
project(memsim CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
option(SANITIZE "Build with AddressSanitizer and UBSan" OFF)

if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra)
  if(SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
  endif()
endif()

add_library(memsim_core src/allocator.cpp src/free_list.cpp src/buddy.cpp
                        src/workload.cpp src/metrics.cpp)
target_include_directories(memsim_core PUBLIC include)

add_executable(memsim src/main.cpp)
target_link_libraries(memsim memsim_core)

enable_testing()
add_executable(memsim_tests tests/tests.cpp)
target_link_libraries(memsim_tests memsim_core)
add_test(NAME memsim_tests COMMAND memsim_tests)
