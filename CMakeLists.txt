cmake_minimum_required(VERSION 3.14)
project(ffmpeg-mv-extract LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)

# Find FFmpeg components (libavcodec, libavformat, libavutil)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED
    libavcodec
    libavformat
    libavutil
)

add_executable(extract_mvs src/main.cpp)
target_include_directories(extract_mvs PRIVATE ${FFMPEG_INCLUDE_DIRS})
target_link_libraries(extract_mvs PRIVATE ${FFMPEG_LIBRARIES})
target_compile_options(extract_mvs PRIVATE ${FFMPEG_CFLAGS_OTHER})
