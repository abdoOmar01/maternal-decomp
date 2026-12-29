cmake_minimum_required(VERSION 3.20)
project(maternal C)

set(CMAKE_C_STANDARD 11)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(ROM "${CMAKE_SOURCE_DIR}/maternal.nes" CACHE FILEPATH "Path to the EarthBound Beginnings iNES ROM")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED sdl2)

set(GEN "${CMAKE_SOURCE_DIR}/gen")
set(GEN_SOURCES ${GEN}/dispatch.c)
# banks 1-18 hold only map and object data
set(CODE_BANKS 0)
foreach(b RANGE 19 30)
  list(APPEND CODE_BANKS ${b})
endforeach()
foreach(b ${CODE_BANKS})
  list(APPEND GEN_SOURCES ${GEN}/bank${b}.c)
endforeach()

file(GLOB TOOL_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tools/*.py)
file(GLOB OVERRIDE_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.c)
file(GLOB COVERAGE_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/coverage*.txt)

add_custom_command(
  OUTPUT ${GEN_SOURCES} ${GEN}/funcs.h ${GEN}/symbols.h ${GEN}/vars.h
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/recomp.py --rom ${ROM} --out ${GEN} --src ${CMAKE_SOURCE_DIR}/src
  DEPENDS ${TOOL_SOURCES} ${OVERRIDE_SOURCES} ${COVERAGE_FILES} ${CMAKE_SOURCE_DIR}/config/maternal.yaml ${ROM}
  COMMENT "Recompiling 6502 code from the ROM"
  VERBATIM)

# the ROM's data, with the changes from the files of `tools/assets.py unpack` if there are any
set(ASSETS "${CMAKE_SOURCE_DIR}/assets" CACHE PATH "Folder with the unpacked data of the game")
file(GLOB_RECURSE ASSET_FILES CONFIGURE_DEPENDS ${ASSETS}/*)
file(GLOB ASSET_TOOLS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tools/editable/*.py)
set(ROM_DATA "${CMAKE_BINARY_DIR}/rom_data.c")
# -DLANGUAGE=ar: the Arabic version, with the texts of translation/ar (tools/editable/arabic.py)
set(LANGUAGE "en" CACHE STRING "en or ar")
if(LANGUAGE STREQUAL "ar")
  set(TRANSLATION "${CMAKE_SOURCE_DIR}/translation/ar" CACHE PATH "Folder with the Arabic texts")
  file(GLOB TRANSLATION_FILES CONFIGURE_DEPENDS ${TRANSLATION}/*.txt ${TRANSLATION}/*.yaml)
  file(GLOB ARABIC_PICTURES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/config/arabic_*.txt)
  list(APPEND TRANSLATION_FILES ${ARABIC_PICTURES})
elseif(NOT LANGUAGE STREQUAL "en")
  message(FATAL_ERROR "LANGUAGE must be en or ar")
endif()
add_custom_command(
  OUTPUT ${ROM_DATA}
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/assets.py build ${ROM_DATA} ${ROM} ${ASSETS} ${TRANSLATION}
  DEPENDS ${ASSET_FILES} ${TRANSLATION_FILES} ${ASSET_TOOLS} ${CMAKE_SOURCE_DIR}/tools/assets.py ${CMAKE_SOURCE_DIR}/tools/rom.py ${ROM}
  COMMENT "Packing the game's data"
  VERBATIM)

add_executable(maternal
  runtime/main.c runtime/cpu.c runtime/ppu.c runtime/apu.c runtime/state.c runtime/mmc3.c runtime/wide.c runtime/settings.c runtime/decomp.c runtime/fuzz.c
  ${OVERRIDE_SOURCES}
  ${GEN_SOURCES} ${ROM_DATA})

target_include_directories(maternal PRIVATE runtime ${GEN} ${SDL2_INCLUDE_DIRS})
target_compile_options(maternal PRIVATE "$<$<COMPILE_LANGUAGE:C>:-Wall;-Wno-unused-label;-Wno-unused-parameter>")
# generated code has very large functions; -O1 keeps compile time sane
set_source_files_properties(${GEN_SOURCES} ${ROM_DATA} PROPERTIES COMPILE_OPTIONS "-O1")

# the globe of the title screen as the icon
if(WIN32)
  set(ICON "${CMAKE_BINARY_DIR}/maternal.ico")
  add_custom_command(
    OUTPUT ${ICON}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/icon.py ${ICON} ${ROM}
    DEPENDS ${CMAKE_SOURCE_DIR}/tools/icon.py ${CMAKE_SOURCE_DIR}/tools/rom.py ${CMAKE_SOURCE_DIR}/tools/editable/pictures.py
            ${CMAKE_SOURCE_DIR}/runtime/ppu.c ${ROM}
    COMMENT "Drawing the icon"
    VERBATIM)
  target_sources(maternal PRIVATE runtime/maternal.rc)
  target_include_directories(maternal PRIVATE ${CMAKE_BINARY_DIR})
  set_source_files_properties(runtime/maternal.rc PROPERTIES OBJECT_DEPENDS ${ICON})
endif()

if(LANGUAGE STREQUAL "ar")
  set_target_properties(maternal PROPERTIES OUTPUT_NAME maternal-ar)
endif()

option(STATIC_SDL "Link SDL2 statically" ON)
if(STATIC_SDL)
  string(REPLACE "-mwindows" "" SDL_LIBS "${SDL2_STATIC_LDFLAGS}")
  string(REPLACE "-lSDL2main" "" SDL_LIBS "${SDL_LIBS}")
  separate_arguments(SDL_LIBS)
  target_link_libraries(maternal PRIVATE -static ${SDL_LIBS})
else()
  target_link_libraries(maternal PRIVATE ${SDL2_LINK_LIBRARIES})
endif()

option(WIN32_GUI "Build as a Windows GUI app (no console window)" ON)
if(WIN32_GUI)
  target_link_options(maternal PRIVATE -mwindows)
endif()

option(TEST_COVERAGE "Count executed lines of src/, for tools/tested.py" OFF)
if(TEST_COVERAGE)
  set_source_files_properties(${OVERRIDE_SOURCES} PROPERTIES COMPILE_OPTIONS "--coverage;-O0")
  set_source_files_properties(runtime/main.c PROPERTIES COMPILE_DEFINITIONS COUNTERS="${CMAKE_BINARY_DIR}/runs")
  target_link_options(maternal PRIVATE --coverage)
endif()
