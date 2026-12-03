cmake_minimum_required(VERSION 3.22.1)
project(rainlight LANGUAGES CXX)

add_library(rainlight SHARED rainlight.cpp game.cpp android_bridge.cpp)
target_compile_features(rainlight PRIVATE cxx_std_17)
target_compile_options(rainlight PRIVATE -Wall -Wextra)
target_link_libraries(rainlight PRIVATE android)
