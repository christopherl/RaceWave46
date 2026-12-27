cmake_minimum_required(VERSION 3.20)
project(Wr64RiderDetailTests LANGUAGES C CXX)
enable_testing()
get_filename_component(WR64_ROOT "../.." ABSOLUTE BASE_DIR "${CMAKE_CURRENT_LIST_DIR}")
add_executable(wr64_rider_geometry_test geometry_test.cpp "${WR64_ROOT}/src/wr64_rider_geometry.cpp")
target_compile_features(wr64_rider_geometry_test PRIVATE cxx_std_20)
target_include_directories(wr64_rider_geometry_test PRIVATE "${WR64_ROOT}/include")
add_test(NAME rider_geometry COMMAND wr64_rider_geometry_test)

# The native test needs generated code and a private ROM; neither is included.
set(WR64_TEST_ROM "" CACHE FILEPATH "Optional private unmodified USA Rev1 ROM")
set(WR64_GENERATED_ROOT "${WR64_ROOT}" CACHE PATH "Directory holding RecompiledFuncsPoint0")
if(WR64_TEST_ROM)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(NATIVE "${CMAKE_CURRENT_BINARY_DIR}/native_riders.c")
    add_custom_command(OUTPUT "${NATIVE}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/extract_native.py"
            "${WR64_ROOT}" "${NATIVE}" "${WR64_GENERATED_ROOT}"
        DEPENDS extract_native.py "${WR64_ROOT}/config/us.rev1.toml"
            "${WR64_GENERATED_ROOT}/RecompiledFuncsPoint0/funcs_6.c"
            "${WR64_GENERATED_ROOT}/RecompiledFuncsPoint0/funcs_10.c" VERBATIM)
    add_executable(wr64_rider_native_test native_test.cpp "${NATIVE}"
        "${WR64_ROOT}/src/wr64_rider_geometry.cpp" "${WR64_ROOT}/src/wr64_rider_detail.cpp")
    target_compile_features(wr64_rider_native_test PRIVATE cxx_std_20)
    target_include_directories(wr64_rider_native_test PRIVATE "${CMAKE_CURRENT_LIST_DIR}/stubs"
        "${WR64_ROOT}/include" "${WR64_GENERATED_ROOT}/RecompiledFuncsPoint0"
        "${WR64_ROOT}/lib/N64ModernRuntime/N64Recomp/include")
    foreach(MODE RANGE 4)
        add_test(NAME rider_native_loader_mode${MODE} COMMAND wr64_rider_native_test "${WR64_TEST_ROM}" ${MODE} 0)
    endforeach()
    add_test(NAME rider_native_loader_mode3_upper COMMAND wr64_rider_native_test "${WR64_TEST_ROM}" 3 4)
endif()
