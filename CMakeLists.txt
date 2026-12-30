cmake_minimum_required(VERSION 3.14)

# Desktop build, e.g. for testing: the Arduino API is provided by the
# Arduino-Emulator.
project(TinyVNC LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(TVNC_IS_TOP_LEVEL ON)
else()
  set(TVNC_IS_TOP_LEVEL OFF)
endif()
option(TVNC_BUILD_EXAMPLES "Build the examples" ${TVNC_IS_TOP_LEVEL})
option(TVNC_BUILD_TESTS "Build the tests" ${TVNC_IS_TOP_LEVEL})

# The dependencies are fetched from GitHub. To use local checkouts instead:
#   -DFETCHCONTENT_SOURCE_DIR_TINYGPU=/path/to/TinyGPU
#   -DFETCHCONTENT_SOURCE_DIR_ARDUINO_EMULATOR=/path/to/Arduino-Emulator
#   -DFETCHCONTENT_SOURCE_DIR_TINYMATERIALDESIGN=/path/to/TinyMaterialDesign
include(FetchContent)
set(TGPU_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(USE_HTTPS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(tinygpu
  GIT_REPOSITORY https://github.com/pschatzmann/TinyGPU.git
  GIT_TAG main)
FetchContent_Declare(arduino_emulator
  GIT_REPOSITORY https://github.com/pschatzmann/Arduino-Emulator.git
  GIT_TAG main)
FetchContent_MakeAvailable(tinygpu arduino_emulator)

# Don't report the warnings of the emulator headers: sketches use -Werror
get_target_property(TVNC_EMULATOR_INCLUDES arduino_emulator INTERFACE_INCLUDE_DIRECTORIES)
set_property(TARGET arduino_emulator APPEND PROPERTY
  INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${TVNC_EMULATOR_INCLUDES}")

# Header-only library
add_library(TinyVNC INTERFACE)
add_library(TinyVNC::TinyVNC ALIAS TinyVNC)
target_include_directories(TinyVNC INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(TinyVNC INTERFACE TinyGPU arduino_emulator)
target_compile_features(TinyVNC INTERFACE cxx_std_17)

if(TVNC_BUILD_EXAMPLES)
  # only needed by some of the examples
  set(TMD_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(TMD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(tinymaterialdesign
    GIT_REPOSITORY https://github.com/pschatzmann/TinyMaterialDesign.git
    GIT_TAG main)
  FetchContent_MakeAvailable(tinymaterialdesign)
  add_subdirectory(examples)
endif()

if(TVNC_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
