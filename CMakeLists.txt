cmake_minimum_required(VERSION 3.14)
project(TermScribe C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(tabulate INTERFACE)
add_library(tabulate::tabulate ALIAS tabulate)
target_include_directories(tabulate INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tabulate/include"
)

find_package(Threads REQUIRED)

add_library(sqlite3_amalgamation STATIC third_party/sqlite3/sqlite3.c)
target_include_directories(sqlite3_amalgamation PUBLIC third_party/sqlite3)
target_link_libraries(sqlite3_amalgamation PUBLIC Threads::Threads ${CMAKE_DL_LIBS})

add_executable(termscribe
    main.cpp
    src/BashHistory.cpp
    src/PathManager.cpp
    src/Storage.cpp
    src/TimeUtils.cpp
    src/History.cpp
)

target_include_directories(termscribe PRIVATE
    include
    third_party/cli11
)

target_link_libraries(termscribe PRIVATE
    sqlite3_amalgamation
    tabulate::tabulate
)
