# Copyright (c) 2026 Greg
cmake_minimum_required(VERSION 3.20)
project(overwinlay LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
  message(FATAL_ERROR "Overwinlay is a Windows-only app.")
endif()

add_executable(overwinlay WIN32
  src/main.cpp
  src/overlay.cpp
  src/capture.cpp
  src/storage.cpp
  assets/app.rc
)

target_include_directories(overwinlay PRIVATE
  src
  third_party/webview2/include
)

target_compile_definitions(overwinlay PRIVATE
  UNICODE
  _UNICODE
  WIN32_LEAN_AND_MEAN
  NOMINMAX
  _WIN32_WINNT=0x0A00
)

target_link_libraries(overwinlay PRIVATE
  user32
  gdi32
  shell32
  ole32
  oleaut32
  uuid
  windowscodecs
  shlwapi
)

if(MINGW)
  target_link_options(overwinlay PRIVATE -municode -static)
endif()

add_custom_command(TARGET overwinlay POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/x64/WebView2Loader.dll"
    "$<TARGET_FILE_DIR:overwinlay>/WebView2Loader.dll"
  COMMENT "Copying WebView2 loader next to the exe"
)

# Запускается при каждой сборке, чтобы правки в web/ попадали к exe без пересборки.
add_custom_target(web_assets ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/web"
    "$<TARGET_FILE_DIR:overwinlay>/web"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/samples"
    "$<TARGET_FILE_DIR:overwinlay>/samples"
  COMMENT "Copying web and sample assets next to the exe"
)
add_dependencies(web_assets overwinlay)
