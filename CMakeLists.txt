cmake_minimum_required(VERSION 3.20)
project(clouddrive CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion -Wno-sign-conversion)

add_library(clouddrive INTERFACE)
target_include_directories(clouddrive INTERFACE include)

add_executable(cdsync src/cdsync.cpp)
target_link_libraries(cdsync PRIVATE clouddrive)

enable_testing()
add_subdirectory(tests)
