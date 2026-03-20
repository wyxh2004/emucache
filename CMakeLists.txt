cmake_minimum_required(VERSION 3.10.0)
project(emucache VERSION 0.1.0 LANGUAGES C CXX)

add_executable(emucache main.cpp)
target_compile_features(emucache PRIVATE cxx_std_17)
target_compile_options(emucache PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
enable_testing()

set(CPACK_PROJECT_NAME ${PROJECT_NAME})
set(CPACK_PROJECT_VERSION ${PROJECT_VERSION})
include(CPack)
