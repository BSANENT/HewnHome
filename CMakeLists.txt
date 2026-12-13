cmake_minimum_required(VERSION 3.21)
project(HewnHome VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Network Test)
# Qt PDF lets a PDF sketch be traced. Without it, photos and scans still work.
find_package(Qt6 6.4 QUIET OPTIONAL_COMPONENTS Pdf)
qt_standard_project_setup()

option(HEWN_BUILD_TESTS "Build unit tests" ON)

add_subdirectory(src/core)
add_subdirectory(src/app)

option(HEWN_BUILD_TOOLS "Build developer tools (roofshot)" OFF)
if(HEWN_BUILD_TOOLS)
  add_subdirectory(tools)
endif()

if(HEWN_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
