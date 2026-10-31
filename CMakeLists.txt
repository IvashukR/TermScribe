cmake_minimum_required(VERSION 3.14)
project(TermScribe CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(termscribe
    main.cpp
    src/PathManager.cpp
    include/PathManager.hpp
)

target_include_directories(termscribe PRIVATE include)