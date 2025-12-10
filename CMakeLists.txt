cmake_minimum_required(VERSION 3.25)
project(CryptWalker)

set(CMAKE_CXX_STANDARD 20)

# Tell CMake where Homebrew's ncurses lives
set(CURSES_INCLUDE_DIR /opt/homebrew/opt/ncurses/include)
set(CURSES_LIBRARY /opt/homebrew/opt/ncurses/lib/libncurses.dylib)

include_directories(${CURSES_INCLUDE_DIR})

add_executable(CryptWalker main.cpp)

target_link_libraries(CryptWalker ${CURSES_LIBRARY})
