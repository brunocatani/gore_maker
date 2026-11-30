cmake_minimum_required(VERSION 3.25)
project(GoreMaker VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The lab compiles SCISSORS' own source, never a copy of it.
set(SCISSORS_SOURCE_DIR "" CACHE PATH "The src folder of the SCISSORS checkout")
set(COMMONLIB_INCLUDE_DIR "" CACHE PATH "CommonLibF4VR's include folder (the engine value types SCISSORS' headers name)")
foreach(required SCISSORS_SOURCE_DIR COMMONLIB_INCLUDE_DIR)
    if(NOT IS_DIRECTORY "${${required}}")
        message(FATAL_ERROR "${required} is not set to a folder; set it in CMakeUserPresets.json")
    endif()
endforeach()

find_package(spdlog CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(directxtex CONFIG REQUIRED)

add_executable(gore_maker
    src/Actor.cpp
    src/Images.cpp
    src/Renderer.cpp
    src/Skin.cpp
    src/main.cpp)
target_include_directories(gore_maker PRIVATE "${SCISSORS_SOURCE_DIR}" "${COMMONLIB_INCLUDE_DIR}")
target_compile_definitions(gore_maker PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_compile_options(gore_maker PRIVATE /W3 /permissive- /utf-8)
target_link_libraries(gore_maker PRIVATE spdlog::spdlog nlohmann_json::nlohmann_json Microsoft::DirectXTex d3d11 d3dcompiler dxguid)
