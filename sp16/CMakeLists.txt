cmake_minimum_required(VERSION 3.16)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION" PRO8_VERSION LIMIT_COUNT 1)
# CMake and platform bundle metadata require a numeric version.
string(REGEX REPLACE "-.*$" "" PRO8_BUNDLE_VERSION "${PRO8_VERSION}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION")
project(PRO8_SP16 VERSION ${PRO8_BUNDLE_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(SP16PLUGINS_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../../sp16plugins" CACHE PATH "Path to the sp16plugins SDK checkout")
set(CLAP_INCLUDE_DIR "${SP16PLUGINS_SDK}/third_party/clap/include" CACHE PATH "CLAP headers")
set(SP16PLUGINS_INCLUDE_DIR "${SP16PLUGINS_SDK}/include" CACHE PATH "SP-16 screen headers")
include("${SP16PLUGINS_SDK}/template/cmake/sp16plugins.cmake")
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(bank "${CMAKE_CURRENT_SOURCE_DIR}/../plugin/resources/banks/A.syx")
set(embedded "${CMAKE_CURRENT_BINARY_DIR}/factory_bank.h")
add_custom_command(OUTPUT "${embedded}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/embed_bank.py" "${bank}" "${embedded}"
    DEPENDS "${bank}" embed_bank.py
    VERBATIM)

set(plate "${CMAKE_CURRENT_BINARY_DIR}/plate.h")
add_custom_command(OUTPUT "${plate}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/embed_plate.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/pro8-plate.bmp" "${plate}"
    DEPENDS assets/pro8-plate.bmp embed_plate.py VERBATIM)

sp16plugins_add_plugin(PRO8 plugin.cpp parameters.cpp screen.cpp canvas.cpp
                      ../dsp/p800_engine.cpp "${embedded}" "${plate}")
target_include_directories(PRO8 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(PRO8 PRIVATE PRO8_SP16=1 PRO8_SP16_VERSION="${PRO8_VERSION}")
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(PRO8 PRIVATE -Wall -Wextra -ffp-contract=off -fno-math-errno)
endif()
if(APPLE)
    set_target_properties(PRO8 PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER "com.hdslave.pro8-sp16")
endif()

option(BUILD_TESTING "Build the SP-16 DSP regression tests" OFF)
if(BUILD_TESTING)
    enable_testing()
    add_executable(pro8-filter-bend-test tests/filter_bend.cpp ../dsp/p800_engine.cpp)
    target_include_directories(pro8-filter-bend-test PRIVATE ../dsp)
    target_compile_definitions(pro8-filter-bend-test PRIVATE PRO8_SP16=1)
    target_compile_options(pro8-filter-bend-test PRIVATE $<TARGET_PROPERTY:PRO8,COMPILE_OPTIONS>)
    add_test(NAME filter-bend COMMAND pro8-filter-bend-test)

    add_executable(pro8-oscillator-octave-test tests/oscillator_octave.cpp)
    target_include_directories(pro8-oscillator-octave-test PRIVATE ../dsp)
    target_compile_definitions(pro8-oscillator-octave-test PRIVATE PRO8_SP16=1)
    target_compile_options(pro8-oscillator-octave-test PRIVATE $<TARGET_PROPERTY:PRO8,COMPILE_OPTIONS>)
    add_test(NAME oscillator-octave COMMAND pro8-oscillator-octave-test)

    add_executable(pro8-dsp-equivalence-test tests/dsp_equivalence.cpp ../dsp/p800_engine.cpp)
    target_include_directories(pro8-dsp-equivalence-test PRIVATE ../dsp)
    target_compile_definitions(pro8-dsp-equivalence-test PRIVATE PRO8_SP16=1)
    target_compile_options(pro8-dsp-equivalence-test PRIVATE $<TARGET_PROPERTY:PRO8,COMPILE_OPTIONS>)
    add_test(NAME dsp-equivalence COMMAND pro8-dsp-equivalence-test)
endif()
