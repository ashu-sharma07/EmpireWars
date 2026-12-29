cmake_minimum_required(VERSION 3.16)
project(EmpireWars VERSION 3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(SDL2 REQUIRED)

add_executable(EmpireWars
  src/main.cpp
  src/Game.cpp
  src/AI.cpp
  src/Settings.cpp
  src/Audio.cpp
  src/Renderer.cpp
  src/FontTTF.cpp
  src/RenderWorld.cpp
  src/RenderUnits.cpp
  src/RenderUI.cpp
)

target_include_directories(EmpireWars PRIVATE src)

if(TARGET SDL2::SDL2)
  target_link_libraries(EmpireWars PRIVATE SDL2::SDL2)
else()
  target_include_directories(EmpireWars PRIVATE ${SDL2_INCLUDE_DIRS})
  target_link_libraries(EmpireWars PRIVATE ${SDL2_LIBRARIES})
endif()

if(MSVC)
  target_compile_options(EmpireWars PRIVATE /W3)
else()
  target_compile_options(EmpireWars PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
