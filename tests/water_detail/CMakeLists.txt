cmake_minimum_required(VERSION 3.20)
project(Wr64WaterDetailTests LANGUAGES CXX)
enable_testing()
get_filename_component(WR64_ROOT "../.." ABSOLUTE BASE_DIR "${CMAKE_CURRENT_LIST_DIR}")
add_executable(wr64_water_detail_test water_detail_test.cpp)
target_compile_features(wr64_water_detail_test PRIVATE cxx_std_20)
target_include_directories(wr64_water_detail_test PRIVATE "${WR64_ROOT}/lib/rt64/src")
add_test(NAME water_detail COMMAND wr64_water_detail_test "${WR64_ROOT}/lib/rt64/src/shaders")

find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(SHADERS "${WR64_ROOT}/lib/rt64/src/shaders")
set(CURVE_SHADER "${CMAKE_CURRENT_BINARY_DIR}/curve_shader.inl")
add_custom_command(OUTPUT "${CURVE_SHADER}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/extract_geometry.py" "${SHADERS}" "${CURVE_SHADER}"
    DEPENDS extract_geometry.py "${SHADERS}/Wr64WaterCurveGS.hlsl" "${SHADERS}/Wr64WaterCurve.hlsli" "${SHADERS}/Wr64WaterDetail.hlsli"
    VERBATIM)
add_executable(wr64_water_curve_test curve_test.cpp "${CURVE_SHADER}")
target_compile_features(wr64_water_curve_test PRIVATE cxx_std_20)
target_include_directories(wr64_water_curve_test PRIVATE "${WR64_ROOT}/lib/rt64/src"
    "${WR64_ROOT}/lib/rt64/src/contrib/hlslpp/include" "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME water_curve COMMAND wr64_water_curve_test)
