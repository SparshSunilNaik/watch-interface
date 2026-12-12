# Desktop build of the Elma harvesting watch: Windows simulator + C++ tests.
# The ESP32 firmware is built separately with PlatformIO (firmware/).
cmake_minimum_required(VERSION 3.24)
project(elma_watch LANGUAGES C CXX VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 99)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(ELMA_BUILD_SIMULATOR "Build the SDL2 watch simulator" ON)
option(ELMA_BUILD_TESTS "Build the C++ unit tests" ON)
set(ELMA_FIRMWARE_VERSION "1.0.0-sim" CACHE STRING "Version string reported by the simulator")

# ---------------------------------------------------------------- dependencies
include(FetchContent)
set(FETCHCONTENT_BASE_DIR "${CMAKE_SOURCE_DIR}/.tools/deps/fc" CACHE PATH "" FORCE)
set(FETCHCONTENT_QUIET ON)

FetchContent_Declare(lvgl
  URL https://github.com/lvgl/lvgl/archive/refs/tags/v9.4.0.tar.gz
  URL_HASH SHA256=932c864de98431b38c5758a87f1de12bbee7b76943b8312bcf13d2f29ac14627
  SOURCE_SUBDIR _not_a_cmake_project_
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_Declare(httplib
  URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.70.0.tar.gz
  URL_HASH SHA256=8692d235059c79e96967688f172e9db0ae3a3aebceeeadbe8606f28418775a48
  SOURCE_SUBDIR _not_a_cmake_project_
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(lvgl httplib)

set(ELMA_SINGLE_HEADERS "${FETCHCONTENT_BASE_DIR}/single-headers")
function(elma_fetch_header url sha256 dest)
  if(NOT EXISTS "${ELMA_SINGLE_HEADERS}/${dest}")
    file(DOWNLOAD "${url}" "${ELMA_SINGLE_HEADERS}/${dest}" EXPECTED_HASH SHA256=${sha256} TLS_VERIFY ON)
  endif()
endfunction()
elma_fetch_header(https://github.com/bblanchon/ArduinoJson/releases/download/v7.4.3/ArduinoJson-v7.4.3.h
  ab5fbb8268b846b5f4bc5a5fee11bb2c96f7b8b846f5bef6540afb6a9cc76a5b ArduinoJson.h)
elma_fetch_header(https://raw.githubusercontent.com/doctest/doctest/v2.5.3/doctest/doctest.h
  cfd518a3ef90f67e1f3ba514df23fb3627437de1a2feeba78cf5062a40021421 doctest.h)
elma_fetch_header(https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_image_write.h
  5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b stb_image_write.h)

# ---------------------------------------------------------------- LVGL
file(GLOB_RECURSE LVGL_SOURCES CONFIGURE_DEPENDS "${lvgl_SOURCE_DIR}/src/*.c" "${lvgl_SOURCE_DIR}/src/*.cpp")
add_library(lvgl STATIC ${LVGL_SOURCES})
target_include_directories(lvgl PUBLIC "${lvgl_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/shared/config")
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE=1)
target_compile_options(lvgl PRIVATE -w)

# ---------------------------------------------------------------- shared watch code
# Everything in shared/ is the code that also runs on the ESP32-S3.
file(GLOB ELMA_SHARED_SOURCES CONFIGURE_DEPENDS
  shared/core/*.cpp shared/policy/*.cpp shared/protocol/*.cpp shared/storage/*.cpp
  shared/sync/*.cpp shared/ui/*.cpp shared/assets/fonts/*.c)
add_library(elma_shared STATIC ${ELMA_SHARED_SOURCES})
target_include_directories(elma_shared PUBLIC shared "${ELMA_SINGLE_HEADERS}")
target_link_libraries(elma_shared PUBLIC lvgl)
target_compile_definitions(elma_shared PUBLIC ARDUINOJSON_ENABLE_STD_STRING=1 ARDUINOJSON_USE_LONG_LONG=1)
set(ELMA_WARNINGS -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter)
target_compile_options(elma_shared PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${ELMA_WARNINGS}>)

# ---------------------------------------------------------------- desktop platform layer
file(GLOB ELMA_DESKTOP_SOURCES CONFIGURE_DEPENDS simulator/watch/src/platform/*.cpp)
add_library(elma_desktop STATIC ${ELMA_DESKTOP_SOURCES})
target_include_directories(elma_desktop PUBLIC simulator/watch/src "${httplib_SOURCE_DIR}")
target_link_libraries(elma_desktop PUBLIC elma_shared)
target_compile_definitions(elma_desktop PUBLIC ELMA_FIRMWARE_VERSION="${ELMA_FIRMWARE_VERSION}"
  _WIN32_WINNT=0x0A00 CPPHTTPLIB_NO_EXCEPTIONS=0)
target_compile_options(elma_desktop PRIVATE ${ELMA_WARNINGS})
if(WIN32)
  target_link_libraries(elma_desktop PUBLIC ws2_32 crypt32)
endif()

# ---------------------------------------------------------------- simulator
if(ELMA_BUILD_SIMULATOR)
  if(NOT SDL2_DIR AND EXISTS "${CMAKE_SOURCE_DIR}/.tools/SDL2/cmake")
    set(SDL2_DIR "${CMAKE_SOURCE_DIR}/.tools/SDL2/cmake")
  endif()
  find_package(SDL2 REQUIRED CONFIG)
  add_executable(elma_watch_sim simulator/watch/src/main.cpp simulator/watch/src/sdl_window.cpp)
  target_link_libraries(elma_watch_sim PRIVATE elma_desktop SDL2::SDL2)
  target_compile_definitions(elma_watch_sim PRIVATE SDL_MAIN_HANDLED)
  target_compile_options(elma_watch_sim PRIVATE ${ELMA_WARNINGS})
  if(MINGW)
    target_link_options(elma_watch_sim PRIVATE -static-libgcc -static-libstdc++ -static)
  endif()
  # Ship SDL2.dll next to the executable.
  add_custom_command(TARGET elma_watch_sim POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:elma_watch_sim>)
endif()

# ---------------------------------------------------------------- tests
if(ELMA_BUILD_TESTS)
  enable_testing()
  file(GLOB ELMA_TEST_SOURCES CONFIGURE_DEPENDS tests/unit/*.cpp)
  add_executable(elma_unit_tests ${ELMA_TEST_SOURCES})
  target_link_libraries(elma_unit_tests PRIVATE elma_desktop)
  target_compile_options(elma_unit_tests PRIVATE ${ELMA_WARNINGS})
  if(MINGW)
    target_link_options(elma_unit_tests PRIVATE -static-libgcc -static-libstdc++ -static)
  endif()
  add_test(NAME elma_unit_tests COMMAND elma_unit_tests)
endif()
