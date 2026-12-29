cmake_minimum_required(VERSION 3.22)

# the app carries the version of the firmware it runs: OSVersion "240." and OSVersionBuild ".075"
# make version 2.4.0, build 75
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/../../linnstrument-firmware.ino FIRMWARE_VERSION_LINES
  REGEX "^const char\\* OSVersion(Build)? = ")
string(REGEX MATCH "OSVersion = \"([0-9])([0-9])([0-9])" _ "${FIRMWARE_VERSION_LINES}")
set(FIRMWARE_VERSION ${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3})
string(REGEX MATCH "OSVersionBuild = \"\\.0*([0-9]+)" _ "${FIRMWARE_VERSION_LINES}")
set(FIRMWARE_BUILD ${CMAKE_MATCH_1})
project(VirtualLinnStrument VERSION ${FIRMWARE_VERSION} LANGUAGES C CXX)

# Virtual LinnStrument: the real firmware, compiled for the desktop against the stand-ins the
# tests use, behind a window that draws its lights and turns the mouse into touches, with a
# virtual MIDI port named like the instrument. See README.md.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

set(JUCE_VERSION_TAG 9.0.6)
set(JUCE_PATH "" CACHE PATH "A local JUCE checkout to use instead of fetching ${JUCE_VERSION_TAG}")
# a checkout of another version, as one fetched before the tag moved on, is fetched again instead
if(JUCE_PATH)
  file(STRINGS ${JUCE_PATH}/CMakeLists.txt juce_project REGEX "project\\(JUCE VERSION")
  string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" juce_found "${juce_project}")
  if(NOT juce_found STREQUAL JUCE_VERSION_TAG)
    message(STATUS "JUCE in ${JUCE_PATH} is ${juce_found}, not ${JUCE_VERSION_TAG}, which is fetched instead")
    set(JUCE_PATH "")
  endif()
endif()
# JUCE with the changes kept as patches in Patches (its README says why each one), applied here to
# whichever JUCE is used, a patch already applied left as it is, and none missing
function(linn_patch_juce dir)
  file(GLOB patches ${CMAKE_CURRENT_SOURCE_DIR}/Patches/*.patch)
  foreach(patch ${patches})
    # JUCE's sources have CRLF line endings and the patches LF
    execute_process(COMMAND git apply --ignore-whitespace --reverse --check ${patch}
      WORKING_DIRECTORY ${dir} RESULT_VARIABLE applied OUTPUT_QUIET ERROR_QUIET)
    if(NOT applied EQUAL 0)
      execute_process(COMMAND git apply --ignore-whitespace ${patch} WORKING_DIRECTORY ${dir} RESULT_VARIABLE result)
      if(NOT result EQUAL 0)
        message(FATAL_ERROR "${patch} doesn't apply to the JUCE in ${dir}")
      endif()
      message(STATUS "applied ${patch} to the JUCE in ${dir}")
    endif()
  endforeach()
endfunction()
if(JUCE_PATH)
  linn_patch_juce(${JUCE_PATH})
  add_subdirectory(${JUCE_PATH} juce)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG ${JUCE_VERSION_TAG}
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
  linn_patch_juce(${juce_SOURCE_DIR})
endif()

set(REPO ${CMAKE_CURRENT_SOURCE_DIR}/../..)
# how many engines can run the firmware at once, each with a copy of its own (Firmware.cmake);
# one unless more are asked for
set(LINN_FIRMWARE_COPIES 1 CACHE STRING "Copies of the firmware compiled into the app")
include(Firmware.cmake)
linn_firmware(${REPO} ${LINN_FIRMWARE_COPIES})

juce_add_gui_app(VirtualLinnStrument
  PRODUCT_NAME "Virtual LinnStrument"
  COMPANY_NAME "Roger Linn Design"
  BUNDLE_ID com.rogerlinndesign.virtuallinnstrument
  ICON_BIG Resources/Icon/Icon-512.png
  VERSION ${PROJECT_VERSION}
  BUILD_VERSION ${FIRMWARE_BUILD})
juce_generate_juce_header(VirtualLinnStrument)
add_dependencies(VirtualLinnStrument MergedSketch)

set(BUILD_INFO ${CMAKE_CURRENT_BINARY_DIR}/BuildInfo/BuildInfo.h)
add_custom_target(BuildInfo
  COMMAND ${CMAKE_COMMAND} -DREPO=${REPO} -DOUT=${BUILD_INFO} -P ${CMAKE_CURRENT_SOURCE_DIR}/BuildInfo.cmake
  BYPRODUCTS ${BUILD_INFO})
add_dependencies(VirtualLinnStrument BuildInfo)
target_include_directories(VirtualLinnStrument PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/BuildInfo)

juce_add_binary_data(VirtualLinnStrumentData SOURCES
  Resources/Fonts/Mulish-Bold.ttf
  Resources/Fonts/Mulish-Regular.ttf
  Resources/Nameplate/Nameplate128.png
  Resources/Nameplate/Nameplate200.png
  Resources/Nameplate/Name128.png
  Resources/Nameplate/Name200.png)

target_sources(VirtualLinnStrument PRIVATE
  Source/Main.cpp
  Source/Choices.cpp
  Source/MainComponent.cpp
  Source/Surface.cpp
  Source/TouchTracker.cpp
  Source/Engine.cpp
  Source/Commands.cpp
  Source/LinnLookAndFeel.cpp
  ${FIRMWARE_SOURCES})

# a build from a release before 2.4.0, which has no text over MIDI (tools/virtual/build-release.sh)
option(VIRTUAL_OLD_FIRMWARE "The sketch predates firmware 2.4.0" OFF)
if(VIRTUAL_OLD_FIRMWARE)
  set_property(SOURCE ${FIRMWARE_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS VIRTUAL_OLD_FIRMWARE)
endif()

target_compile_definitions(VirtualLinnStrument PRIVATE
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:VirtualLinnStrument,JUCE_PRODUCT_NAME>"
  JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:VirtualLinnStrument,JUCE_VERSION>")

target_link_libraries(VirtualLinnStrument PRIVATE
  VirtualLinnStrumentData
  juce::juce_gui_extra
  juce::juce_audio_devices
  juce::juce_recommended_config_flags
  juce::juce_recommended_warning_flags)

# the tests of the app's own code, see Tests/VirtualTests.cpp
juce_add_console_app(VirtualTests PRODUCT_NAME "VirtualTests")
juce_generate_juce_header(VirtualTests)
add_dependencies(VirtualTests MergedSketch BuildInfo)
target_sources(VirtualTests PRIVATE
  Tests/VirtualTests.cpp
  Source/Commands.cpp
  Source/Choices.cpp
  Source/Surface.cpp
  Source/TouchTracker.cpp
  Source/Engine.cpp
  Source/LinnLookAndFeel.cpp
  ${FIRMWARE_SOURCES})
target_include_directories(VirtualTests PRIVATE Source ${CMAKE_CURRENT_BINARY_DIR}/BuildInfo)
target_compile_definitions(VirtualTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/Tests")
target_link_libraries(VirtualTests PRIVATE
  VirtualLinnStrumentData
  juce::juce_gui_extra
  juce::juce_audio_devices
  juce::juce_recommended_config_flags
  juce::juce_recommended_warning_flags)
