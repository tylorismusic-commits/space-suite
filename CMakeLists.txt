cmake_minimum_required(VERSION 3.16)
# The wrappers take their bundle version from PROJECT_VERSION and the plug-in
# reports src/version.hpp, so read the header here and keep one source of
# truth.  A hard-coded project version left the AU/VST3 announcing the previous
# release after a bump, which is also what makes a host keep its cached copy.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/src/version.hpp" _suite_version_line
     REGEX "(kVersion[ \t]*=[ \t]*\"|_VERSION[ \t]+\")")
string(REGEX MATCH "([0-9]+)\\.([0-9]+)\\.([0-9]+)" _suite_version
       "${_suite_version_line}")
if(NOT _suite_version)
  message(FATAL_ERROR "could not read the version from src/version.hpp")
endif()
project(space_suite VERSION ${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
include(GNUInstallDirs)

# Shared header-only DSP (ADAA, biquad, envelope, oversampling, dynamics).
set(HEARTH_DSP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/hearth-dsp"
    CACHE PATH "Path to the hearth-dsp checkout")
if(NOT EXISTS "${HEARTH_DSP_DIR}/include/hdsp/hdsp.hpp")
  message(FATAL_ERROR "hearth-dsp not found at ${HEARTH_DSP_DIR}")
endif()
include_directories("${HEARTH_DSP_DIR}/include")

enable_testing()

set(CLAP_DIR "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}/clap"
    CACHE PATH "Directory where CLAP bundles are installed")
# The LV2 default search path does not include ~/.local/lib/lv2, so the
# prefix-relative default is only correct for system installs.  For a
# per-user install pass -DLV2_DIR=~/.lv2.
set(LV2_DIR "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}/lv2"
    CACHE PATH "Directory where the LV2 bundle is installed")

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)

# Hosts load every plug-in with global scope; without hidden visibility the
# dynamic linker can bind this plug-in's symbols to another Suite plug-in's.
function(suite_hide_symbols target)
  set_target_properties(${target} PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES)
endfunction()
if(NOT APPLE)
  pkg_check_modules(LV2 REQUIRED IMPORTED_TARGET lv2)
endif()
pkg_check_modules(CAIRO REQUIRED IMPORTED_TARGET cairo)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
# The editor host on Linux is X11; macOS builds the Cocoa editor instead.
option(SUITE_NO_X11 "Skip X11 editor targets (portable subset)" OFF)
if(APPLE OR SUITE_NO_X11)
  set(SUITE_X11 OFF)
else()
  pkg_check_modules(X11 REQUIRED IMPORTED_TARGET x11)
  set(SUITE_X11 ON)
endif()

set(SPACE_UI_SOURCES src/ui/panel.cpp)

set(SPACE_RESOURCE_FILES
  "${CMAKE_SOURCE_DIR}/assets/fonts/Jost-ExtraBold.ttf"
  "${CMAKE_SOURCE_DIR}/assets/fonts/OFL.txt")

# ---------------------------------------------------------------------------
# CLAP plugin: three pages, one cairo editor (Cocoa on macOS, X11 on Linux).
# On macOS the plug-in is packaged as a bundle with its resources, plus VST3
# and AUv2 wrappers embedding the same CLAP.
# ---------------------------------------------------------------------------
if(APPLE)
enable_language(OBJCXX)
add_library(space_suite MODULE
  src/clap/space_suite_clap.cpp
  ${SPACE_UI_SOURCES}
  src/ui/cocoa_view.mm)
target_include_directories(space_suite PRIVATE
  "${CMAKE_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/third_party/clap/include"
  ${CAIRO_INCLUDE_DIRS})
target_compile_definitions(space_suite PRIVATE SUITE_MACOS_COCOA=1)
target_compile_options(space_suite PRIVATE -fobjc-arc)
target_link_libraries(space_suite PRIVATE
  PkgConfig::CAIRO PkgConfig::FREETYPE
  "-framework Cocoa" "-framework CoreGraphics" "-framework QuartzCore"
  Threads::Threads ${CMAKE_DL_LIBS})
target_compile_features(space_suite PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(space_suite PRIVATE -Wall -Wextra -fvisibility=hidden)
endif()
set_target_properties(space_suite PROPERTIES
  PREFIX ""
  OUTPUT_NAME "SpaceSuite"
  SUFFIX ".dylib"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/macos")

set(SPACE_CLAP_BUNDLE "${CMAKE_BINARY_DIR}/clap/SpaceSuite.clap")
find_program(DYLIBBUNDLER dylibbundler)
add_custom_target(space_suite_bundle ALL
  COMMAND ${CMAKE_COMMAND} -E remove_directory "${SPACE_CLAP_BUNDLE}"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "${SPACE_CLAP_BUNDLE}/Contents/MacOS"
  COMMAND ${CMAKE_COMMAND} -E copy
          "$<TARGET_FILE:space_suite>"
          "${SPACE_CLAP_BUNDLE}/Contents/MacOS/SpaceSuite"
  COMMAND ${CMAKE_COMMAND} -E copy
          "${CMAKE_SOURCE_DIR}/packaging/macos/Info.plist"
          "${SPACE_CLAP_BUNDLE}/Contents/Info.plist"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "${SPACE_CLAP_BUNDLE}/Contents/Resources/SpaceSuite.resources"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SPACE_RESOURCE_FILES}
          "${SPACE_CLAP_BUNDLE}/Contents/Resources/SpaceSuite.resources/"
  DEPENDS space_suite ${SPACE_RESOURCE_FILES})
if(DYLIBBUNDLER)
  add_custom_command(TARGET space_suite_bundle POST_BUILD
    COMMAND "${DYLIBBUNDLER}" -od -b
            -x "${SPACE_CLAP_BUNDLE}/Contents/MacOS/SpaceSuite"
            -d "${SPACE_CLAP_BUNDLE}/Contents/Frameworks"
            -p "@loader_path/../Frameworks")
endif()
# ---------------------------------------------------------------------------
# VST3 and AUv2 projections of the same CLAP (clap-wrapper)
#
# Both wrappers load the .clap we just built from their own Contents/PlugIns,
# so the bundles stay self-contained: no copy of the plug-in has to be
# installed for the wrapper to work.
# ---------------------------------------------------------------------------
set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES ON)
add_subdirectory(third_party/clap-wrapper EXCLUDE_FROM_ALL)

set(SPACE_VST3_BUNDLE "${CMAKE_BINARY_DIR}/vst3/SpaceSuite.vst3")
set(SPACE_AUV2_BUNDLE "${CMAKE_BINARY_DIR}/au/SpaceSuite.component")

add_library(space_suite_vst3 MODULE)
add_dependencies(space_suite_vst3 space_suite_bundle)
target_add_vst3_wrapper(TARGET space_suite_vst3
  OUTPUT_NAME "SpaceSuite"
  BUNDLE_IDENTIFIER "com.tylorismusic.spacesuite"
  BUNDLE_VERSION "${PROJECT_VERSION}"
  ASSET_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/vst3"
  MACOS_EMBEDDED_CLAP_LOCATION "${SPACE_CLAP_BUNDLE}")

add_library(space_suite_auv2 MODULE)
add_dependencies(space_suite_auv2 space_suite_bundle)
target_add_auv2_wrapper(TARGET space_suite_auv2
  OUTPUT_NAME "SpaceSuite"
  BUNDLE_IDENTIFIER "com.tylorismusic.spacesuite"
  BUNDLE_VERSION "${PROJECT_VERSION}"
  MANUFACTURER_NAME "tylorismusic"
  MANUFACTURER_CODE "Tylr"
  SUBTYPE_CODE "SsSu"
  INSTRUMENT_TYPE "aufx"
  MACOS_EMBEDDED_CLAP_LOCATION "${SPACE_CLAP_BUNDLE}")
# The AUv2 build helper loads the CLAP bundle to read its metadata, and
# clap-wrapper only orders it after the CLAP library -- not after our bundle
# target, whose POST_BUILD runs dylibbundler over the same bundle.  Without
# this the helper can dlopen a bundle that is being rewritten (SIGSEGV).
add_dependencies(space_suite_auv2-build-helper space_suite_bundle)
set_target_properties(space_suite_auv2 PROPERTIES
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/au")

# The wrapper generates Contents/Info.plist with its AudioComponents entry at
# build time and copies it PRE_BUILD, but CMake writes its own default bundle
# plist when the wrapper links -- and only then.  A build where the CLAP
# changed but the wrapper did not relink kept whatever plist happened to be
# there, which is how a component ends up registered nowhere.  An always-run
# target installs the generated plist after every build; the signing targets
# depend on it, so the signature covers it.
add_custom_target(space_suite_auv2_plist ALL
  COMMAND ${CMAKE_COMMAND} -E copy
          "${CMAKE_BINARY_DIR}/space_suite_auv2-build-helper-output/auv2_Info.plist"
          "$<TARGET_BUNDLE_DIR:space_suite_auv2>/Contents/Info.plist"
  COMMENT "Installing the generated AUv2 Info.plist"
  DEPENDS space_suite_auv2)

# Embedding the CLAP happens PRE_BUILD, which invalidates any signature the
# wrapper had, so re-sign the finished bundles.
find_program(CODESIGN codesign)
if(CODESIGN)
  add_custom_target(space_suite_vst3_sign ALL
    COMMAND "${CODESIGN}" --force --deep --sign - "${SPACE_VST3_BUNDLE}"
    COMMENT "Ad-hoc signing ${SPACE_VST3_BUNDLE}"
    DEPENDS space_suite_vst3
    VERBATIM)
  add_custom_target(space_suite_auv2_sign ALL
    COMMAND "${CODESIGN}" --force --deep --sign - "${SPACE_AUV2_BUNDLE}"
    COMMENT "Ad-hoc signing ${SPACE_AUV2_BUNDLE}"
    DEPENDS space_suite_auv2
    VERBATIM)
  add_dependencies(space_suite_auv2_sign space_suite_auv2_plist)

# clap-wrapper embeds the CLAP and reads its metadata in PRE_BUILD steps, and
# add_dependencies only *orders* the build -- it does not re-link the wrapper
# when the CLAP changes.  A build that changed only the CLAP therefore kept the
# previously embedded copy: the .clap was new but the AU/VST3 still loaded the
# old plug-in (and reported the old version).  Touching a source that both
# wrappers compile forces a re-link, which re-runs the embed and the metadata
# helper.  The cost is one small compile and link per build.
file(WRITE "${CMAKE_BINARY_DIR}/wrapper_stamp.cpp" "// wrapper build stamp\n")
add_custom_target(space_suite_wrapper_stamp ALL
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_BINARY_DIR}/wrapper_stamp.cpp"
  COMMENT "Stamping the wrapper rebuild")
foreach(_wrapper space_suite_vst3 space_suite_auv2)
  target_sources(${_wrapper} PRIVATE "${CMAKE_BINARY_DIR}/wrapper_stamp.cpp")
  add_dependencies(${_wrapper} space_suite_wrapper_stamp)
endforeach()
endif()

install(DIRECTORY "${SPACE_CLAP_BUNDLE}" DESTINATION "${CLAP_DIR}")
elseif(SUITE_X11)
add_library(space_suite MODULE
  src/clap/space_suite_clap.cpp
  ${SPACE_UI_SOURCES})
target_include_directories(space_suite PRIVATE
  "${CMAKE_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/third_party/clap/include")
target_link_libraries(space_suite PRIVATE
  PkgConfig::CAIRO PkgConfig::FREETYPE PkgConfig::X11
  Threads::Threads ${CMAKE_DL_LIBS})
target_compile_features(space_suite PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(space_suite PRIVATE -Wall -Wextra -fvisibility=hidden)
endif()
set_target_properties(space_suite PROPERTIES
  PREFIX ""
  OUTPUT_NAME "SpaceSuite"
  SUFFIX ".clap"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/clap")

add_custom_target(space_suite_bundle ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/clap/SpaceSuite.resources"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SPACE_RESOURCE_FILES}
          "${CMAKE_BINARY_DIR}/clap/SpaceSuite.resources/"
  DEPENDS space_suite ${SPACE_RESOURCE_FILES})

install(TARGETS space_suite LIBRARY DESTINATION "${CLAP_DIR}")
install(FILES ${SPACE_RESOURCE_FILES}
        DESTINATION "${CLAP_DIR}/SpaceSuite.resources")
endif()  # APPLE / SUITE_X11

# ---------------------------------------------------------------------------
# Tests and tools
# ---------------------------------------------------------------------------
add_executable(space_dsp_test test/test_dsp.cpp)
target_include_directories(space_dsp_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_compile_features(space_dsp_test PRIVATE cxx_std_17)
add_test(NAME space_dsp COMMAND space_dsp_test)

add_executable(space_panel_test test/test_panel.cpp ${SPACE_UI_SOURCES})
target_include_directories(space_panel_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(space_panel_test PRIVATE PkgConfig::CAIRO PkgConfig::FREETYPE)
target_compile_features(space_panel_test PRIVATE cxx_std_17)
add_test(NAME space_panel COMMAND space_panel_test)

add_executable(space_geometry_test test/test_geometry.cpp)
target_include_directories(space_geometry_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(space_geometry_test PRIVATE PkgConfig::CAIRO)
target_compile_features(space_geometry_test PRIVATE cxx_std_17)
add_test(NAME space_geometry COMMAND space_geometry_test)

add_executable(space_layout_test test/test_layout.cpp ${SPACE_UI_SOURCES})
target_include_directories(space_layout_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(space_layout_test PRIVATE PkgConfig::CAIRO PkgConfig::FREETYPE)
target_compile_features(space_layout_test PRIVATE cxx_std_17)
add_test(NAME space_layout COMMAND space_layout_test)

add_executable(space_ui_preview test/ui_preview.cpp ${SPACE_UI_SOURCES})
target_include_directories(space_ui_preview PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(space_ui_preview PRIVATE PkgConfig::CAIRO PkgConfig::FREETYPE)
target_compile_features(space_ui_preview PRIVATE cxx_std_17)

if(SUITE_X11)
add_executable(space_clap_host_test test/clap_host_test.cpp)
target_include_directories(space_clap_host_test PRIVATE
  "${CMAKE_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/third_party/clap/include")
target_link_libraries(space_clap_host_test PRIVATE ${CMAKE_DL_LIBS})
target_compile_features(space_clap_host_test PRIVATE cxx_std_17)
add_dependencies(space_clap_host_test space_suite_bundle)

add_executable(space_peer_insert_test test/peer_insert_test.cpp)
target_include_directories(space_peer_insert_test PRIVATE
  "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/third_party/clap/include")
target_link_libraries(space_peer_insert_test PRIVATE ${CMAKE_DL_LIBS})
target_compile_features(space_peer_insert_test PRIVATE cxx_std_17)
add_dependencies(space_peer_insert_test space_suite_bundle)
# The peer bus is a Linux shared-memory feature; on macOS the client is a
# no-op, so the test has nothing to map.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME space_peer_insert
    COMMAND space_peer_insert_test "${CMAKE_BINARY_DIR}/clap/SpaceSuite.clap")
endif()
add_test(NAME space_clap_host
  COMMAND space_clap_host_test "${CMAKE_BINARY_DIR}/clap/SpaceSuite.clap")

add_executable(space_reaper_embed_test test/reaper_embed_test.cpp)
target_include_directories(space_reaper_embed_test PRIVATE
  "${CMAKE_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/third_party/clap/include")
target_link_libraries(space_reaper_embed_test PRIVATE
  PkgConfig::CAIRO PkgConfig::FREETYPE ${CMAKE_DL_LIBS})
target_compile_features(space_reaper_embed_test PRIVATE cxx_std_17)
add_dependencies(space_reaper_embed_test space_suite_bundle)
add_test(NAME space_reaper_embed
  COMMAND space_reaper_embed_test "${CMAKE_BINARY_DIR}/clap/SpaceSuite.clap"
          "${CMAKE_BINARY_DIR}/clap/SpaceSuite.resources")
endif()  # SUITE_X11

# ---------------------------------------------------------------------------
# Metadata generator: emits lv2/*.ttl from src/params.hpp and src/presets.hpp.
# The test fails if the committed TTL files are stale.
# ---------------------------------------------------------------------------
add_executable(space_ttl_gen tools/gen_ttl.cpp)
target_include_directories(space_ttl_gen PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_compile_features(space_ttl_gen PRIVATE cxx_std_17)
add_test(NAME space_ttl
  COMMAND space_ttl_gen --check --root "${CMAKE_SOURCE_DIR}")

# ---------------------------------------------------------------------------
# LV2 build: same DSP and panel as the CLAP, exposed as an LV2 plugin + X11 UI.
# ---------------------------------------------------------------------------
pkg_check_modules(LILV QUIET IMPORTED_TARGET lilv-0)

set(LV2_BUNDLE_DIR "${CMAKE_BINARY_DIR}/lv2/space-suite.lv2")

if(NOT APPLE)
add_library(space_suite_lv2 MODULE src/space_suite_lv2.cpp)
target_include_directories(space_suite_lv2 PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(space_suite_lv2 PRIVATE PkgConfig::LV2)
target_compile_features(space_suite_lv2 PRIVATE cxx_std_17)
set_target_properties(space_suite_lv2 PROPERTIES
  PREFIX ""
  OUTPUT_NAME "space_suite"
  LIBRARY_OUTPUT_DIRECTORY "${LV2_BUNDLE_DIR}")
endif()

if(SUITE_X11)
add_library(space_suite_lv2_ui MODULE src/ui/lv2_ui.cpp ${SPACE_UI_SOURCES})
target_include_directories(space_suite_lv2_ui PRIVATE
  "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/third_party/clap/include")
target_link_libraries(space_suite_lv2_ui PRIVATE
  PkgConfig::CAIRO PkgConfig::FREETYPE PkgConfig::X11
  PkgConfig::LV2 Threads::Threads)
target_compile_features(space_suite_lv2_ui PRIVATE cxx_std_17)
set_target_properties(space_suite_lv2_ui PROPERTIES
  PREFIX ""
  OUTPUT_NAME "space_suite_ui"
  LIBRARY_OUTPUT_DIRECTORY "${LV2_BUNDLE_DIR}")

add_custom_target(space_suite_lv2_bundle ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${LV2_BUNDLE_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/lv2/manifest.ttl"
          "${CMAKE_SOURCE_DIR}/lv2/space_suite.ttl"
          "${CMAKE_SOURCE_DIR}/lv2/presets.ttl"
          "${CMAKE_SOURCE_DIR}/assets/fonts/Jost-ExtraBold.ttf"
          "${CMAKE_SOURCE_DIR}/assets/fonts/OFL.txt"
          "${LV2_BUNDLE_DIR}/"
  DEPENDS space_suite_lv2 space_suite_lv2_ui)

# Release tarball: both bundles, ready to drop into ~/.lv2 and ~/.clap.
add_custom_target(dist
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/dist"
  COMMAND ${CMAKE_COMMAND} -E tar czf
          "${CMAKE_BINARY_DIR}/dist/space-suite-${PROJECT_VERSION}-linux-x86_64.tar.gz"
          lv2/space-suite.lv2 clap/SpaceSuite.clap clap/SpaceSuite.resources
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  DEPENDS space_suite_lv2_bundle space_suite_bundle
  COMMENT "Packing space-suite-${PROJECT_VERSION}")
endif()  # SUITE_X11

if(NOT APPLE)
  install(TARGETS space_suite_lv2 LIBRARY DESTINATION "${LV2_DIR}/space-suite.lv2")
  if(SUITE_X11)
    install(TARGETS space_suite_lv2_ui
            LIBRARY DESTINATION "${LV2_DIR}/space-suite.lv2")
  endif()
  install(FILES
    lv2/manifest.ttl
    lv2/space_suite.ttl
    lv2/presets.ttl
    assets/fonts/Jost-ExtraBold.ttf
    assets/fonts/OFL.txt
    DESTINATION "${LV2_DIR}/space-suite.lv2")
endif()

if(LILV_FOUND AND SUITE_X11)
  add_executable(space_lv2_host_test test/lv2_host_test.cpp)
  target_include_directories(space_lv2_host_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
  target_link_libraries(space_lv2_host_test PRIVATE PkgConfig::LILV)
  target_compile_features(space_lv2_host_test PRIVATE cxx_std_17)
  add_dependencies(space_lv2_host_test space_suite_lv2_bundle)
  add_test(NAME space_lv2_host
    COMMAND space_lv2_host_test "${LV2_BUNDLE_DIR}")
endif()

if(TARGET space_suite)
  suite_hide_symbols(space_suite)
endif()
if(TARGET space_suite_lv2)
  suite_hide_symbols(space_suite_lv2)
endif()
if(TARGET space_suite_lv2_ui)
  suite_hide_symbols(space_suite_lv2_ui)
endif()
