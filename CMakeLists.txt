cmake_minimum_required(VERSION 3.18)
cmake_policy(SET CMP0091 NEW)

# The debug scheme requires the Partiels document test/mtvp.ptldoc (to be
# created with the Partiels application), hence it is disabled by default.
option(MTVP_ENABLE_DEBUG "Enables the debug scheme using the Partiels application" ON)

### Models only ###
set(MTVP_MODELS_ONLY OFF CACHE BOOL "Only downloads the gguf models (used by the CI cache, without CrispASR and the other dependencies)")

### Manual only ###
set(MTVP_MANUAL_ONLY OFF CACHE BOOL "Only generates the documentation (without the models, CrispASR and the other dependencies)")

set(MTVP_TESTER_ENABLE ON CACHE BOOL "Enables the tests (the vamp plugin tester and the analysis test)")
set(MTVP_TESTER_TIMEOUT 600 CACHE STRING "The timeout in seconds of the test with the vamp plugin tester (zero for no timeout)")

### Sccache ###
set(MTVP_USE_SCCACHE OFF CACHE BOOL "Uses sccache as the compiler launcher")
if(MTVP_USE_SCCACHE AND NOT MTVP_MODELS_ONLY)
  if(NOT CMAKE_C_COMPILER_LAUNCHER AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
    find_program(MTVP_SCCACHE_PROGRAM sccache)
    if(MTVP_SCCACHE_PROGRAM)
      set(CMAKE_C_COMPILER_LAUNCHER "${MTVP_SCCACHE_PROGRAM}" CACHE STRING "C compiler launcher" FORCE)
      set(CMAKE_CXX_COMPILER_LAUNCHER "${MTVP_SCCACHE_PROGRAM}" CACHE STRING "C++ compiler launcher" FORCE)
      set(MTVP_SCCACHE_LAUNCHER_MANAGED ON CACHE INTERNAL "Whether the MT3 Vamp Plugin enabled the compiler launcher with sccache")
      message(VERBOSE "sccache found, compiler launcher enabled")
    else()
      message(VERBOSE "sccache not found, continuing without compiler cache")
    endif()
  endif()
elseif(MTVP_SCCACHE_LAUNCHER_MANAGED)
  unset(CMAKE_C_COMPILER_LAUNCHER CACHE)
  unset(CMAKE_CXX_COMPILER_LAUNCHER CACHE)
  unset(MTVP_SCCACHE_LAUNCHER_MANAGED CACHE)
  message(VERBOSE "sccache compiler launcher disabled")
endif()

set(CMAKE_XCODE_GENERATE_SCHEME ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.3" CACHE STRING "Minimum OS X deployment version")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "Default value for MSVC_RUNTIME_LIBRARY of targets" FORCE)
set(CMAKE_POSITION_INDEPENDENT_CODE TRUE CACHE BOOL "Default value for POSITION_INDEPENDENT_CODE of targets" FORCE)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE CACHE BOOL "Default value for INTERPROCEDURAL_OPTIMIZATION of targets" FORCE)

if(NOT MTVP_MODELS_ONLY AND NOT MTVP_MANUAL_ONLY)
### Include Vamp (IVE) ###
set(IVE_BUILD_HOST_LIBRARY OFF)
set(IVE_BUILD_PLUGIN_LIBRARY ON)
add_subdirectory(ircam-vamp-extension EXCLUDE_FROM_ALL)

### Include CrispASR ###
# Only the implementation of MT3 by CrispASR (src/mt3.cpp and the loader of
# the gguf models) and the ggml library of CrispASR are compiled (see the
# mtvp-mt3 target below), the rest of CrispASR is not configured. The submodule
# is the dev/mt3-vamp branch of the Ircam-Partiels fork of CrispASR that
# exposes the streaming transcription of MT3 (mt3_stream_*) so that the plugin
# can analyze the audio stream segment by segment (it should be proposed
# upstream).
set(MTVP_CRISPASR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/CrispASR")

# The model runs on the Metal backend of ggml on macOS (the shaders are
# embedded in the binary so that the bundle is self-contained) and on the CPU
# backend on the other platforms (the other GPU backends are not compiled).
# The CPU backend is still used by the scheduler of ggml for the operations
# that are not supported by Metal and when no Metal device is available (the
# environment variable CRISPASR_MT3_GPU=0 forces the CPU backend).
set(BUILD_SHARED_LIBS OFF CACHE BOOL "ggml: build shared libraries" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "ggml: optimize the build for the current system" FORCE)
set(GGML_BACKEND_DL OFF CACHE BOOL "ggml: use dynamic backend loading" FORCE)
set(GGML_BUILD_TESTS OFF CACHE BOOL "ggml: build tests" FORCE)
set(GGML_BUILD_EXAMPLES OFF CACHE BOOL "ggml: build examples" FORCE)
if(APPLE)
  set(GGML_METAL ON CACHE BOOL "ggml: use Metal" FORCE)
  set(GGML_METAL_EMBED_LIBRARY ON CACHE BOOL "ggml: embed Metal library" FORCE)
else()
  set(GGML_METAL OFF CACHE BOOL "ggml: use Metal" FORCE)
endif()
set(GGML_BLAS OFF CACHE BOOL "ggml: use BLAS" FORCE)
option(GGML_OPENMP "ggml: use OpenMP" OFF)
option(GGML_CCACHE "ggml: use ccache" OFF)
option(GGML_CPU "ggml: enable CPU backend" ON)

# As CrispASR, the limit of the tensor names is increased before ggml is added
# so that the definition is identical for all the targets.
add_compile_definitions(GGML_MAX_NAME=128)
add_subdirectory(CrispASR/ggml EXCLUDE_FROM_ALL)

# Set specific compile options and properties for ggml and MT3 targets
function(set_ggml_options)
  foreach(target IN LISTS ARGN)
    if(TARGET ${target})
      if(CMAKE_GENERATOR STREQUAL "Xcode")
        target_compile_options(${target} PRIVATE -Wno-shorten-64-to-32 -Wno-implicit-float-conversion -Wno-shadow-field-in-constructor -Wno-missing-noreturn -Wno-unused-parameter)
        set_target_properties(${target} PROPERTIES XCODE_ATTRIBUTE_GCC_WARN_64_TO_32_BIT_CONVERSION "NO")
        set_target_properties(${target} PROPERTIES STATIC_LIBRARY_OPTIONS "-no_warning_for_no_symbols")
      elseif(UNIX)
        target_compile_options(${target} PRIVATE -Wno-unused-function -Wno-unused-parameter -Wno-c99-extensions)
      elseif(MSVC)
        target_compile_options(${target} PRIVATE /wd4005 /wd4244 /wd4305 /wd4068 /wd4047 /wd4024 /wd4267)
      endif()
    endif()
  endforeach()
endfunction()
endif()

### Project ###
project(MT3VampPlugin VERSION 1.0.0 LANGUAGES C CXX)

if(NOT MTVP_MODELS_ONLY AND NOT MTVP_MANUAL_ONLY)
# The implementation of MT3 by CrispASR (the sources of CrispASR are compiled
# with -O3 as in CrispASR).
add_library(mtvp-mt3 STATIC
  ${MTVP_CRISPASR_DIR}/src/mt3.h
  ${MTVP_CRISPASR_DIR}/src/mt3.cpp
  ${MTVP_CRISPASR_DIR}/src/core/gguf_loader.h
  ${MTVP_CRISPASR_DIR}/src/core/gguf_loader.cpp
)
target_include_directories(mtvp-mt3 PUBLIC ${MTVP_CRISPASR_DIR}/src)
# The loader of the gguf models uses the internal header ggml-backend-impl.h.
target_include_directories(mtvp-mt3 PRIVATE ${MTVP_CRISPASR_DIR}/ggml/src)
target_compile_features(mtvp-mt3 PUBLIC cxx_std_17)
target_link_libraries(mtvp-mt3 PUBLIC ggml ggml-base ggml-cpu)
if(WIN32)
  target_compile_definitions(mtvp-mt3 PRIVATE _USE_MATH_DEFINES NOMINMAX)
endif()
if(NOT MSVC)
  target_compile_options(mtvp-mt3 PRIVATE -O3)
endif()

# The options of the ggml and MT3 targets are set after project() because the
# variables that depend on the compiler (such as MSVC) are not defined before.
set_ggml_options(ggml ggml-cpu ggml-base ggml-metal mtvp-mt3)

if(MSVC)
  set_target_properties(ggml PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  set_target_properties(mtvp-mt3 PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
endif()

### Version ###
execute_process(COMMAND git log -1 --format=%h WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR} OUTPUT_VARIABLE GIT_COMMIT_ID OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
execute_process(COMMAND git status --porcelain WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR} OUTPUT_VARIABLE GIT_HAS_DIFF OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT GIT_HAS_DIFF STREQUAL "")
  set(GIT_COMMIT_ID "${GIT_COMMIT_ID}-head")
endif()

if(NOT MTVP_BUILD_TAG OR MTVP_BUILD_TAG STREQUAL "")
  set(MTVP_BUILD_TAG ${CMAKE_PROJECT_VERSION})
endif()
message(STATUS "MT3 Vamp Plugin: " ${MTVP_BUILD_TAG} " (" ${GIT_COMMIT_ID} ")")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/version.txt ${MTVP_BUILD_TAG})

if(NOT MTVP_MODELS_ONLY AND NOT MTVP_MANUAL_ONLY)
### Package ###
set(VPP_NAME "MT3" CACHE PATH "The name of the project" FORCE)
set(VPP_COMPANY "Ircam" CACHE PATH "The name of the company" FORCE)
set(VPP_URL "www.ircam.fr" CACHE PATH "The URL of the project")
set(VPP_APPID "8d0f3b2e-6a41-4c9e-9b57-2f1e7c4a9d63" CACHE PATH "The unique ID of the project")
set(VPP_BUILD_TAG "${MTVP_BUILD_TAG}" CACHE STRING "The current tag of the project" FORCE)
set(VPP_ABOUT_FILE "${CMAKE_CURRENT_SOURCE_DIR}/resource/About.txt" CACHE PATH "The about file to add to the distribution" FORCE)
set(VPP_CHANGELOG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/resource/ChangeLog.txt" CACHE PATH "The changelog file to add to the distribution" FORCE)
set(VPP_ICON_FILE "${CMAKE_CURRENT_SOURCE_DIR}/resource/Ircam-logo-noir-RS.png" CACHE PATH "The icon file to add to the distribution" FORCE)
set(VPP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/package CACHE PATH "The directory of the package" FORCE)
include(vamp-plugin-packager/vamp-plugin-packager.cmake)
endif()

if(NOT MTVP_MANUAL_ONLY)
### Model ###
# The gguf model is not compiled into the plugin: it is defined in the
# resource/model.txt file (a single line with the Hugging Face repository, the
# name of the file, the revision of the repository and the SHA256 of the file),
# downloaded here and copied into the Resources/models folder of the Vamp bundle
# (see the POST_BUILD command). The CI caches the downloaded model with a key
# that depends on this file (see the workflows), hence modifying the model
# invalidates the cache.
set(MTVP_MODELS_DIR "${CMAKE_CURRENT_BINARY_DIR}/models")
file(MAKE_DIRECTORY "${MTVP_MODELS_DIR}")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/resource/model.txt" MTVP_MODEL_LINES)
list(LENGTH MTVP_MODEL_LINES MTVP_MODEL_COUNT)
if(NOT MTVP_MODEL_COUNT EQUAL 1)
  message(FATAL_ERROR "resource/model.txt must contain a single model (${MTVP_MODEL_COUNT} lines)")
endif()
if(NOT MTVP_MODEL_LINES MATCHES "^([^ ]+) ([^ ]+) ([0-9a-f]+) ([0-9a-f]+)$")
  message(FATAL_ERROR "Invalid line in resource/model.txt: ${MTVP_MODEL_LINES}")
endif()
set(MTVP_MODEL_REPOSITORY "${CMAKE_MATCH_1}")
set(MTVP_MODEL_NAME "${CMAKE_MATCH_2}")
set(MTVP_MODEL_REVISION "${CMAKE_MATCH_3}")
set(MTVP_MODEL_SHA256 "${CMAKE_MATCH_4}")
set(MTVP_MODEL_FILE "${MTVP_MODEL_NAME}.gguf")
set(MTVP_MODEL_PATH "${MTVP_MODELS_DIR}/${MTVP_MODEL_FILE}")
# The model is downloaded in a temporary file that is only renamed once its
# hash is verified, hence an existing model file is always valid.
if(NOT EXISTS "${MTVP_MODEL_PATH}")
  set(MTVP_MODEL_URL "https://huggingface.co/${MTVP_MODEL_REPOSITORY}/resolve/${MTVP_MODEL_REVISION}/${MTVP_MODEL_FILE}")
  message(STATUS "Downloading model ${MTVP_MODEL_FILE} from ${MTVP_MODEL_URL}")
  file(DOWNLOAD "${MTVP_MODEL_URL}" "${MTVP_MODEL_PATH}.part" SHOW_PROGRESS STATUS MTVP_MODEL_STATUS)
  list(GET MTVP_MODEL_STATUS 0 MTVP_MODEL_STATUS_CODE)
  if(NOT MTVP_MODEL_STATUS_CODE EQUAL 0)
    file(REMOVE "${MTVP_MODEL_PATH}.part")
    message(FATAL_ERROR "Failed to download the model ${MTVP_MODEL_FILE}: ${MTVP_MODEL_STATUS}")
  endif()
  file(SHA256 "${MTVP_MODEL_PATH}.part" MTVP_MODEL_HASH)
  if(NOT MTVP_MODEL_HASH STREQUAL MTVP_MODEL_SHA256)
    file(REMOVE "${MTVP_MODEL_PATH}.part")
    message(FATAL_ERROR "Invalid SHA256 of the model ${MTVP_MODEL_FILE}: ${MTVP_MODEL_HASH} instead of ${MTVP_MODEL_SHA256}")
  endif()
  file(RENAME "${MTVP_MODEL_PATH}.part" "${MTVP_MODEL_PATH}")
endif()
# The whole models directory is copied into the bundle, hence the previous
# models (if resource/model.txt changed) are removed.
file(GLOB MTVP_MODEL_FILES "${MTVP_MODELS_DIR}/*.gguf")
foreach(MTVP_OTHER_MODEL_PATH IN LISTS MTVP_MODEL_FILES)
  get_filename_component(MTVP_OTHER_MODEL_FILE "${MTVP_OTHER_MODEL_PATH}" NAME)
  if(NOT MTVP_OTHER_MODEL_FILE STREQUAL MTVP_MODEL_FILE)
    message(STATUS "Removing the model ${MTVP_OTHER_MODEL_FILE} that is no longer defined in resource/model.txt")
    file(REMOVE "${MTVP_OTHER_MODEL_PATH}")
  endif()
endforeach()
endif()

### Source ###
set(MTVP_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/source/mtvp.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/source/mtvp.h
  ${CMAKE_CURRENT_SOURCE_DIR}/source/mtvp_transcriber.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/source/mtvp_transcriber.h
)
source_group("sources" FILES ${MTVP_SOURCES})

if(NOT MTVP_MODELS_ONLY AND NOT MTVP_MANUAL_ONLY)
### Target ###
add_library(mtvp MODULE ${MTVP_SOURCES})
ive_prepare_plugin_target(mtvp)
target_compile_definitions(mtvp PRIVATE MTVP_MODEL_FILE="${MTVP_MODEL_FILE}")
target_link_libraries(mtvp PRIVATE mtvp-mt3)

if(MTVP_TESTER_ENABLE)
  enable_testing()
endif()

vpp_add_plugin(mtvp
  OUTPUT_NAME ircammt3
  CATFILE ${CMAKE_CURRENT_SOURCE_DIR}/resource/ircammt3.cat
  COPYRIGHT "Copyright 2026 Ircam. MIT License"
  VERSION ${PROJECT_VERSION_MAJOR}
  INSTALL ON
  DEBUG ${MTVP_ENABLE_DEBUG}
  DEBUG_DOCUMENT ${CMAKE_CURRENT_SOURCE_DIR}/test/mtvp.ptldoc
  # The test C1 (Normal input) checks that the plugin loads (no dependency
  # issues) and that the default gguf model of the bundle is loaded. The
  # transcription is tested by the MT3Analysis test below.
  TESTER ${MTVP_TESTER_ENABLE}
  TESTER_ARGUMENTS -a -t C1
  TESTER_TIMEOUT ${MTVP_TESTER_TIMEOUT}
)

# The models folder of the bundle is cleared first so that it never contains
# a model that is no longer defined in resource/model.txt.
add_custom_command(TARGET mtvp POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E rm -rf "$<TARGET_FILE_DIR:mtvp>/../Resources/models"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${MTVP_MODELS_DIR}" "$<TARGET_FILE_DIR:mtvp>/../Resources/models"
)

# The licenses of the plugin, of the third-party libraries and of the models are
# copied into the Resources/licenses folder of the Vamp bundle (hence they are
# distributed with the bundle and the installers). The ThirdPartyNotices.txt file
# lists the components and refers to the license files.
set(MTVP_LICENSES_DIR "$<TARGET_FILE_DIR:mtvp>/../Resources/licenses")
add_custom_command(TARGET mtvp POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${MTVP_LICENSES_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/resource/ThirdPartyNotices.txt" "${MTVP_LICENSES_DIR}/ThirdPartyNotices.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" "${MTVP_LICENSES_DIR}/MT3-Vamp-Plugin.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/resource/MT3-LICENSE.txt" "${MTVP_LICENSES_DIR}/MT3.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "${MTVP_CRISPASR_DIR}/LICENSE" "${MTVP_LICENSES_DIR}/CrispASR.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "${MTVP_CRISPASR_DIR}/ggml/LICENSE" "${MTVP_LICENSES_DIR}/ggml.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "${VAMP_SDK_PATH}/COPYING" "${MTVP_LICENSES_DIR}/vamp-plugin-sdk.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/ircam-vamp-extension/LICENSE" "${MTVP_LICENSES_DIR}/ircam-vamp-extension.txt"
)

if(MTVP_TESTER_ENABLE)
  # The analysis test compiles the sources of the plugin in an executable that
  # is not in the bundle, hence the path of the downloaded model is given to
  # the test (MTVP_TEST_MODEL_PATH).
  # The resampler of CrispASR is compiled to analyze the whole signal as CrispASR
  # (the reference of the analysis by segments).
  add_executable(mtvp_test ${CMAKE_CURRENT_SOURCE_DIR}/test/mtvp_test.cpp ${MTVP_SOURCES} ${MTVP_CRISPASR_DIR}/src/core/audio_resample.cpp)
  set_target_properties(mtvp_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
  target_include_directories(mtvp_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/source")
  target_compile_definitions(mtvp_test PRIVATE PLUGIN_VERSION=${PROJECT_VERSION_MAJOR} MTVP_MODEL_FILE="${MTVP_MODEL_FILE}" MTVP_TEST_MODEL_PATH="${MTVP_MODEL_PATH}")
  target_link_libraries(mtvp_test PRIVATE ive_plugin_static mtvp-mt3)
  if(MSVC)
    target_compile_definitions(mtvp_test PRIVATE _USE_MATH_DEFINES NOMINMAX)
    target_compile_options(mtvp_test PRIVATE /wd4996 /wd4267)
  endif()
  add_test(NAME MT3Analysis COMMAND mtvp_test)
  if(MTVP_TESTER_TIMEOUT GREATER 0)
    set_tests_properties(MT3Analysis PROPERTIES TIMEOUT ${MTVP_TESTER_TIMEOUT})
  endif()
endif()

# The sources are passed as a single list argument.
vpp_create_clang_format_targets(mtvp "${MTVP_SOURCES};${CMAKE_CURRENT_SOURCE_DIR}/test/mtvp_test.cpp")
endif()

if(NOT MTVP_MODELS_ONLY)
### Manual ###
set(MTVP_MANUAL_DIR ${CMAKE_CURRENT_BINARY_DIR}/Manual)
file(MAKE_DIRECTORY ${MTVP_MANUAL_DIR})

file(READ ${CMAKE_CURRENT_SOURCE_DIR}/docs/mt3-manual.md MANUAL_CONTENT)
string(REPLACE "APPVERSION" "${MTVP_BUILD_TAG} (${GIT_COMMIT_ID})" MANUAL_CONTENT ${MANUAL_CONTENT})
string(REPLACE "src=\"../resource/" "src=\"${CMAKE_CURRENT_SOURCE_DIR}/resource/" MANUAL_CONTENT ${MANUAL_CONTENT})
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/mt3-manual.md ${MANUAL_CONTENT})

find_program(MDPDF_EXE "mdpdf")
if(MDPDF_EXE)
  add_custom_target(mtvp_manual COMMAND ${MDPDF_EXE} ${CMAKE_CURRENT_BINARY_DIR}/mt3-manual.md ${MTVP_MANUAL_DIR}/mt3-manual.pdf VERBATIM)
else()
  message(STATUS "Manual target cannot be generated because mdpdf is not found")
endif()

### Publishing ###
set(PROJECT_URL "https://github.com/Ircam-Partiels/mt3-vamp-plugin")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/mt3-release.md "## Downloads\n")
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/mt3-release.md "- [MT3-Linux.zip](${PROJECT_URL}/releases/download/${MTVP_BUILD_TAG}/MT3-Linux.zip)\n")
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/mt3-release.md "- [MT3-MacOS.pkg](${PROJECT_URL}/releases/download/${MTVP_BUILD_TAG}/MT3-MacOS.pkg)\n")
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/mt3-release.md "- [MT3-Windows.exe](${PROJECT_URL}/releases/download/${MTVP_BUILD_TAG}/MT3-Windows.exe)\n")
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/mt3-release.md "- [MT3-Manual.zip](${PROJECT_URL}/releases/download/${MTVP_BUILD_TAG}/MT3-Manual.zip)\n")
endif()
