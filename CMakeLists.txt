cmake_minimum_required(VERSION 3.25)
project(GoreMaker VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The lab compiles SCISSORS' own source, never a copy of it, against the
# engine types' real declarations (CommonLibF4VR's headers).
set(SCISSORS_DIR "" CACHE PATH "The SCISSORS checkout")
set(COMMON_LIB_F4VR_PATH "" CACHE PATH "The CommonLibF4VR checkout")
# What SCISSORS' own headers include: ROCK's and RPS UI Framework's public headers, and the RPS Framework package.
set(ROCK_INCLUDE_DIR "" CACHE PATH "ROCK's public include folder")
set(RPSUI_INCLUDE_DIR "" CACHE PATH "RPS UI Framework's public include folder")
foreach(required SCISSORS_DIR COMMON_LIB_F4VR_PATH ROCK_INCLUDE_DIR RPSUI_INCLUDE_DIR)
    if(NOT IS_DIRECTORY "${${required}}")
        message(FATAL_ERROR "${required} is not set to a folder; set it in CMakeUserPresets.json")
    endif()
endforeach()

# Only CommonLib's headers and its own dependencies are used: the library is
# never built or linked, since no Fallout4VR module is here for it to bind to.
add_subdirectory("${COMMON_LIB_F4VR_PATH}" CommonLibF4 EXCLUDE_FROM_ALL)
find_package(RPSFramework CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(directxtex CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(mmio CONFIG REQUIRED)
find_package(xbyak CONFIG REQUIRED)

add_executable(gore_maker
    src/Actor.cpp
    src/Crash.cpp
    src/Engine.cpp
    src/Hits.cpp
    src/Images.cpp
    src/Renderer.cpp
    src/Scenario.cpp
    src/Skin.cpp
    src/Window.cpp
    src/main.cpp
    # SCISSORS' own source files, compiled as they are.
    "${SCISSORS_DIR}/src/Blood.cpp"
    "${SCISSORS_DIR}/src/BodyRuns.cpp"
    "${SCISSORS_DIR}/src/WoundBones.cpp"
    # The engine's point and matrix arithmetic, and the loader bootstrap made
    # inert as SCISSORS' own standalone tests make it.
    "${COMMON_LIB_F4VR_PATH}/CommonLibF4/src/RE/NetImmerse/NiPoint.cpp"
    "${COMMON_LIB_F4VR_PATH}/CommonLibF4/src/RE/NetImmerse/NiMatrix3.cpp"
    "${SCISSORS_DIR}/tests/StandaloneRuntime.cpp")
target_include_directories(gore_maker PRIVATE "${SCISSORS_DIR}/src" "${ROCK_INCLUDE_DIR}" "${RPSUI_INCLUDE_DIR}" $<TARGET_PROPERTY:CommonLibF4,INTERFACE_INCLUDE_DIRECTORIES>)
target_compile_definitions(gore_maker PRIVATE ENABLE_FALLOUT_VR=1 F4SE_SUPPORT_XBYAK=1 NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_compile_options(gore_maker PRIVATE /W3 /permissive- /utf-8 /EHsc /Zc:preprocessor /Zi)
target_link_options(gore_maker PRIVATE /DEBUG:FULL /OPT:REF /OPT:ICF)
# SCISSORS' own precompiled header: its source files lean on it for the engine types' declarations.
target_precompile_headers(gore_maker PRIVATE "${SCISSORS_DIR}/src/PCH.h")
target_link_libraries(gore_maker PRIVATE $<TARGET_PROPERTY:CommonLibF4,INTERFACE_LINK_LIBRARIES> xbyak::xbyak RPS::Runtime RPS::Settings
    spdlog::spdlog nlohmann_json::nlohmann_json Microsoft::DirectXTex imgui::imgui d3d11 dxgi d3dcompiler dxguid dbghelp)
