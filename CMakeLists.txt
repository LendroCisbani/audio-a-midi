cmake_minimum_required(VERSION 3.22)
set(ATM_BUILD 0 CACHE STRING "Build number")
project(AudioAMidi VERSION 0.2.${ATM_BUILD} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(MSVC)
  add_compile_options(/utf-8)
endif()

set(JUCE_DIR "" CACHE PATH "Local JUCE checkout (downloaded if empty)")
set(ORT_DIR "" CACHE PATH "Unpacked ONNX Runtime release (required)")
if(NOT EXISTS "${ORT_DIR}/include/onnxruntime_cxx_api.h")
  message(FATAL_ERROR "Set ORT_DIR to an unpacked ONNX Runtime release")
endif()

include(FetchContent)
if(JUCE_DIR)
  add_subdirectory(${JUCE_DIR} juce)
else()
  FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                       GIT_TAG 8.0.4 GIT_SHALLOW ON)
  FetchContent_MakeAvailable(juce)
endif()

add_library(a2m_core STATIC core/Decode.cpp core/Filter.cpp core/Model.cpp core/Resample.cpp core/Timing.cpp)
target_include_directories(a2m_core PUBLIC core PRIVATE ${ORT_DIR}/include)
target_link_libraries(a2m_core PRIVATE ${CMAKE_DL_LIBS})

add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE a2m_core)

juce_add_plugin(AudioAMidi
  PRODUCT_NAME "ATM"
  COMPANY_NAME "Lendro Cisbani"
  PLUGIN_MANUFACTURER_CODE Lcis
  PLUGIN_CODE A2md
  FORMATS VST3 Standalone
  VST3_CATEGORIES Fx Tools
  MICROPHONE_PERMISSION_ENABLED TRUE)

juce_add_binary_data(a2m_model SOURCES models/basic_pitch.onnx
  assets/logo_leandro.png assets/logo_eris.png)

target_sources(AudioAMidi PRIVATE src/Plugin.cpp src/Editor.cpp)
target_compile_definitions(AudioAMidi PUBLIC
  ATM_VERSION="${PROJECT_VERSION}"
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_USE_MP3AUDIOFORMAT=1)
target_link_libraries(AudioAMidi PRIVATE a2m_core a2m_model juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Put the runtime next to each binary.
if(WIN32)
  set(ORT_LIB "${ORT_DIR}/lib/onnxruntime.dll")
  set(ORT_NAME onnxruntime.dll)
else()
  set(ORT_LIB "${ORT_DIR}/lib/libonnxruntime.so")
  set(ORT_NAME libonnxruntime.so)
endif()
foreach(format VST3 Standalone)
  add_custom_command(TARGET AudioAMidi_${format} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy "${ORT_LIB}" "$<TARGET_FILE_DIR:AudioAMidi_${format}>/${ORT_NAME}")
endforeach()
