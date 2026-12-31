cmake_minimum_required(VERSION 3.25)
project(consumer LANGUAGES CXX)
set(CMAKE_COMPILE_WARNING_AS_ERROR ON)
find_package(gpui CONFIG REQUIRED)
file(READ "${gpui_DIR}/../../../share/doc/gpui/gpui-version.txt" package_version)
string(STRIP "${package_version}" package_version)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE gpui::gpui)
target_compile_definitions(consumer PRIVATE
  GPUI_PACKAGE_VERSION="${package_version}"
  GPUI_PACKAGE_MAJOR=${gpui_VERSION_MAJOR}
  GPUI_PACKAGE_MINOR=${gpui_VERSION_MINOR}
  GPUI_PACKAGE_PATCH=${gpui_VERSION_PATCH})
