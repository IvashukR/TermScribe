cmake_minimum_required(VERSION 3.14)
project(TermScribe CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
find_package(CLI11 2.4 CONFIG QUIET)
if(NOT CLI11_FOUND)
    FetchContent_Declare(
        CLI11
        GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
        GIT_TAG v2.4.2
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(CLI11)
endif()

add_executable(termscribe
    main.cpp
    src/PathManager.cpp
    include/PathManager.hpp
    include/CommandEvent.hpp
)

target_include_directories(termscribe PRIVATE include)
target_link_libraries(termscribe PRIVATE CLI11::CLI11)
