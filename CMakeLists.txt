cmake_minimum_required(VERSION 3.24)
project(nvapp VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
# No paths of the build computer in the programs
add_compile_options(-Wall -Wextra -ffile-prefix-map=${CMAKE_SOURCE_DIR}=. -ffile-prefix-map=${CMAKE_BINARY_DIR}=build)

include(GNUInstallDirs)
find_package(Qt6 6.8 REQUIRED COMPONENTS Quick QuickDialogs2 QuickTemplates2 Svg Widgets Test)
find_package(Vulkan REQUIRED)
qt_standard_project_setup(REQUIRES 6.8)

set(NVAPP_LIBDIR ${CMAKE_INSTALL_FULL_LIBDIR}/nvapp)

# --- Vulkan layer, loaded into games. The runtime library of C++ is linked in,
# games bring their own version of it.
function(add_layer name)
  add_library(${name} MODULE layer/layer.cpp layer/config.cpp layer/focus.cpp)
  target_include_directories(${name} PRIVATE ${Vulkan_INCLUDE_DIRS})
  target_compile_options(${name} PRIVATE -fvisibility=hidden -Wno-missing-field-initializers ${ARGN})
  target_link_options(${name} PRIVATE -static-libstdc++ -static-libgcc -Wl,--no-undefined ${ARGN})
  set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
                                           LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
  install(TARGETS ${name} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/nvapp)
endfunction()
add_layer(VkLayer_nvapp)

# Older games have 32 bits. Skipped if the compiler can't build for them.
include(CheckCXXSourceCompiles)
set(CMAKE_REQUIRED_FLAGS -m32)
check_cxx_source_compiles("#include <string>\nint main() { return std::string().size(); }" NVAPP_32BIT)
unset(CMAKE_REQUIRED_FLAGS)
if(NVAPP_32BIT)
  add_layer(VkLayer_nvapp32 -m32)
endif()

# --- System memory for CUDA programs, loaded by the dynamic linker
add_library(nvapp-cuda MODULE cuda/fallback.cpp)
target_compile_options(nvapp-cuda PRIVATE -fvisibility=hidden)
target_link_options(nvapp-cuda PRIVATE -static-libstdc++ -static-libgcc -Wl,--no-undefined)
target_link_libraries(nvapp-cuda PRIVATE ${CMAKE_DL_LIBS})
set_target_properties(nvapp-cuda PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
install(TARGETS nvapp-cuda LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/nvapp)

# --- Small programs without Qt
add_executable(nvapp-helper helper/main.cpp src/nvml.cpp)
target_link_libraries(nvapp-helper PRIVATE ${CMAKE_DL_LIBS})
add_executable(nvapp-run run/main.cpp)
target_link_options(nvapp-run PRIVATE -static-libstdc++ -static-libgcc)

# --- App
qt_add_library(nvapp-ui STATIC)
set(QML_FILES)
file(GLOB_RECURSE QML_FILES RELATIVE ${CMAKE_SOURCE_DIR} CONFIGURE_DEPENDS qml/*.qml)
foreach(file ${QML_FILES})
  get_filename_component(short ${file} NAME)
  set_source_files_properties(${file} PROPERTIES QT_RESOURCE_ALIAS ${short})
endforeach()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(nvapp-ui
  URI Nvapp
  VERSION 1.0
  OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/Nvapp
  QML_FILES ${QML_FILES}
  SOURCES
    src/backend.cpp src/backend.h src/displays.cpp src/displays.h src/driver.cpp src/driver.h
    src/games.cpp src/games.h src/gpu.cpp src/gpu.h src/items.cpp src/items.h src/launchers.cpp src/launchers.h
    src/nvml.cpp src/nvml.h src/paths.cpp src/paths.h src/profiles.cpp src/profiles.h src/vibrance.cpp src/vibrance.h
  NO_LINT
  NO_CACHEGEN # that code only runs with the version of Qt it was built with
)
target_include_directories(nvapp-ui PUBLIC src)
file(GLOB ICONS RELATIVE ${CMAKE_SOURCE_DIR} CONFIGURE_DEPENDS qml/icons/*.svg)
foreach(icon ${ICONS})
  get_filename_component(short ${icon} NAME)
  set_source_files_properties(${icon} PROPERTIES QT_RESOURCE_ALIAS icons/${short})
endforeach()
set_source_files_properties(data/nvapp.svg PROPERTIES QT_RESOURCE_ALIAS icon.svg)
qt_add_resources(nvapp-ui icons PREFIX /nvapp FILES ${ICONS} data/nvapp.svg)
target_compile_definitions(nvapp-ui PUBLIC NVAPP_VERSION="${PROJECT_VERSION}"
                                               NVAPP_LIBDIR="${NVAPP_LIBDIR}")
target_link_libraries(nvapp-ui PUBLIC Qt6::Quick Qt6::QuickDialogs2 Qt6::QuickTemplates2 Qt6::Svg Qt6::Widgets ${CMAKE_DL_LIBS})

qt_add_executable(nvapp src/main.cpp)
target_link_libraries(nvapp PRIVATE nvapp-ui nvapp-uiplugin)

# --- Tests
enable_testing()
add_executable(uishots EXCLUDE_FROM_ALL tests/uishots.cpp)
target_link_libraries(uishots PRIVATE nvapp-ui nvapp-uiplugin Qt6::Test)
add_executable(layertest EXCLUDE_FROM_ALL tests/layertest.cpp)
target_link_libraries(layertest PRIVATE Vulkan::Vulkan)
target_compile_options(layertest PRIVATE -Wno-missing-field-initializers)
find_package(SDL3 QUIET)
if(SDL3_FOUND)
  target_link_libraries(layertest PRIVATE SDL3::SDL3)
  target_compile_definitions(layertest PRIVATE WITH_SDL)
endif()
add_executable(cudatest EXCLUDE_FROM_ALL tests/cudatest.cpp)
target_link_libraries(cudatest PRIVATE ${CMAKE_DL_LIBS})
find_program(GLSLC glslc)
if(GLSLC)
  foreach(shader cutout.vert cutout.frag)
    add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/shaders/${shader}.inc
      COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/shaders
      COMMAND ${GLSLC} -mfmt=c -o ${CMAKE_BINARY_DIR}/shaders/${shader}.inc ${CMAKE_SOURCE_DIR}/tests/${shader}
      DEPENDS tests/${shader})
    list(APPEND SHADERS ${CMAKE_BINARY_DIR}/shaders/${shader}.inc)
  endforeach()
  add_executable(cutouttest EXCLUDE_FROM_ALL tests/cutouttest.cpp ${SHADERS})
  target_include_directories(cutouttest PRIVATE ${CMAKE_BINARY_DIR}/shaders)
  target_link_libraries(cutouttest PRIVATE Vulkan::Vulkan)
  target_compile_options(cutouttest PRIVATE -Wno-missing-field-initializers)
endif()
qt_add_executable(unittest tests/unittest.cpp layer/config.cpp)
target_link_libraries(unittest PRIVATE nvapp-ui nvapp-uiplugin Qt6::Test)
add_test(NAME unittest COMMAND unittest)
set_tests_properties(unittest PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# --- Installation
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/nvapp)
install(TARGETS nvapp nvapp-run RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS nvapp-helper RUNTIME DESTINATION ${CMAKE_INSTALL_LIBDIR}/nvapp)
install(FILES data/nvapp.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/io.github.raritytiks.nvapp.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES data/nvapp.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
configure_file(data/nvapp.policy.in nvapp.policy @ONLY)
configure_file(data/nvapp-tuning.service.in nvapp-tuning.service @ONLY)
install(FILES ${CMAKE_BINARY_DIR}/nvapp.policy DESTINATION ${CMAKE_INSTALL_DATADIR}/polkit-1/actions)
install(FILES ${CMAKE_BINARY_DIR}/nvapp-tuning.service DESTINATION lib/systemd/system)

# --- Packages for Debian and Fedora:  cpack -G DEB  or  cpack -G RPM  (Arch: packaging/PKGBUILD)
set(CPACK_PACKAGE_NAME nvapp)
set(CPACK_PACKAGE_CONTACT "nvapp contributors <noreply@nvapp.invalid>")
set(CPACK_PACKAGE_VENDOR "nvapp contributors")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Settings for NVIDIA graphics cards: low latency, frame rate, displays and tuning")
set(CPACK_PACKAGE_DESCRIPTION "Puts the settings of the NVIDIA driver in one place, for all games or for each one. Not affiliated with NVIDIA.")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/raritytiks/nvapp")
set(CPACK_PACKAGING_INSTALL_PREFIX ${CMAKE_INSTALL_PREFIX})
set(CPACK_STRIP_FILES ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION utils)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "qml6-module-qtcore, qml6-module-qtquick, qml6-module-qtquick-dialogs, qml6-module-qtquick-templates, pkexec, polkitd")
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "libkscreen-bin")
set(CPACK_DEBIAN_PACKAGE_SUGGESTS "gamescope")
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
set(CPACK_RPM_PACKAGE_LICENSE MIT)
set(CPACK_RPM_PACKAGE_RELEASE_DIST ON)
set(CPACK_RPM_PACKAGE_REQUIRES "polkit, hicolor-icon-theme")
set(CPACK_RPM_PACKAGE_SUGGESTS "libkscreen, gamescope")
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
  /usr/lib/systemd /usr/lib/systemd/system /usr/share/applications /usr/share/metainfo /usr/share/licenses /usr/share/polkit-1 /usr/share/polkit-1/actions
  /usr/share/icons /usr/share/icons/hicolor /usr/share/icons/hicolor/scalable /usr/share/icons/hicolor/scalable/apps)
include(CPack)
