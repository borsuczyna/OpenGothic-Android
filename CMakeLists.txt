cmake_minimum_required(VERSION 3.16)

project(OpenGothic LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(BUILD_SHARED_LIBS OFF)

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/opengothic)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/opengothic)
set(CMAKE_DEBUG_POSTFIX "")
set(CMAKE_RELWITHDEBINFO_POSTFIX "")
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_SKIP_RPATH ON)

add_library(${PROJECT_NAME} STATIC)
if(ANDROID)
  add_library(Gothic2Notr SHARED)
  add_library(Spacer SHARED)
else()
  add_executable(Gothic2Notr)
  add_executable(Spacer)
endif()

if(MSVC)
  add_definitions(-D_USE_MATH_DEFINES)
  add_definitions(-D_CRT_SECURE_NO_WARNINGS)
  add_definitions(-D_CRT_NONSTDC_NO_DEPRECATE)
  add_definitions(-D_ITERATOR_DEBUG_LEVEL=0)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /wd4800")
endif()

if(NOT MSVC)
  target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wconversion -Wno-strict-aliasing -Werror -Wno-error=unused-private-field)
  if(CMAKE_COMPILER_IS_GNUCC AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "8.0")
    target_compile_options(${PROJECT_NAME} PRIVATE -Wno-class-memaccess)
  endif()
  if(CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "7.1" AND NOT APPLE AND NOT ${CMAKE_CXX_COMPILER_ID} MATCHES "Clang")
    target_compile_options(${PROJECT_NAME} PRIVATE -Wno-format-truncation)
  endif()
  if(UNIX)
    # -rdynamic is needed to allow obtaining meaningful backtraces
    target_link_options(${PROJECT_NAME} PRIVATE -rdynamic)
  endif()
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU") # gcc
    # required by pthread_setname_np()
    add_definitions(-D_GNU_SOURCE)
  endif()
endif()

if(WIN32)
  add_definitions(-DNOMINMAX)
  if(MSVC)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup" )
  elseif(${CMAKE_CXX_COMPILER_ID} MATCHES "Clang")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -mwindows -lpthread")
  else()
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -mwindows -lstdc++fs")
  endif()
elseif(IOS)
  enable_language(OBJCXX)
  set(CMAKE_OSX_DEPLOYMENT_TARGET 15.0)
elseif(APPLE)
  enable_language(OBJCXX)
endif()

if(IOS)
  file(GLOB_RECURSE ObjCSOURCES "common/*.mm")
elseif(APPLE)
  target_link_libraries(${PROJECT_NAME} "-framework AppKit")
  file(GLOB_RECURSE ObjCSOURCES "common/*.mm")
endif()

## OpenGothic

# sources
file(GLOB_RECURSE OPENGOTHIC_SOURCES "common/*.h" "common/*.cpp")

# mods that come with the program
include(cmake/embedmods.cmake)
embed_builtin_mods("${CMAKE_BINARY_DIR}/builtin_mods.cpp" coop devtools)
list(APPEND OPENGOTHIC_SOURCES "${CMAKE_BINARY_DIR}/builtin_mods.cpp")
file(GLOB_RECURSE SPACER_SOURCES "spacer/*.h" "spacer/*.cpp")

target_sources(${PROJECT_NAME} PRIVATE ${OPENGOTHIC_SOURCES} ${ObjCSOURCES})

# shaders
add_subdirectory(shader)
target_link_libraries(${PROJECT_NAME} GothicShaders)

# editor icons and such
add_subdirectory(spacer/assets)

# touch controls: always on Android, optional on desktop (the mouse emulates the touch screen)
option(OPENGOTHIC_TOUCH_UI "Use the touch screen user interface, the mouse emulates touches on desktop" OFF)
if(ANDROID)
  set(OPENGOTHIC_TOUCH_UI ON)
endif()
if(OPENGOTHIC_TOUCH_UI)
  target_compile_definitions(${PROJECT_NAME} PUBLIC OPENGOTHIC_TOUCH_UI)
  add_subdirectory(android/assets)
  target_link_libraries(${PROJECT_NAME} TouchAssets)
endif()

include_directories("common")

## submodule dependencies

# edd-dbg
if(WIN32)
  add_subdirectory(lib/edd-dbg)
  include_directories(lib/edd-dbg/include)
  target_link_libraries(${PROJECT_NAME} edd_dbg)
endif()

if(WIN32)
  target_link_libraries(${PROJECT_NAME} shlwapi DbgHelp ws2_32)
  if(OPENGOTHIC_TOUCH_UI)
    # the gamepad of the desktop build of the touch controls (common/utils/winpad.cpp)
    target_link_libraries(${PROJECT_NAME} dinput8 dxguid)
  endif()
elseif(ANDROID)
  target_link_libraries(${PROJECT_NAME} dl)
elseif(UNIX)
  target_link_libraries(${PROJECT_NAME} -lpthread -ldl)
endif()

# zip (before ZenKit: the packed volumes of Union are blocks of zlib that ZenKit reads with this miniz)
include_directories(lib/miniz)
add_definitions(-DMINIZ_NO_STDIO)

# ZenKit
set(BUILD_SQUISH_WITH_SSE2     OFF CACHE INTERNAL "")
set(ZK_ENABLE_ASAN             OFF CACHE INTERNAL "")
set(ZK_ENABLE_DEPRECATION      OFF CACHE INTERNAL "")
# the volumes of Union (Data/Plugins/zMarkItems.vdf, Union.vdf...): ZenKit takes miniz from cmake/miniz, not from the internet
set(ZK_ENABLE_ZIPPED_VDF       ON  CACHE INTERNAL "")
set(FETCHCONTENT_SOURCE_DIR_MINIZ "${CMAKE_CURRENT_SOURCE_DIR}/cmake/miniz" CACHE INTERNAL "")

include(cmake/zenkitpatch.cmake)
add_subdirectory(lib/ZenKit)
if(NOT MSVC)
  # the writer of the packed volumes keeps the result of mz_compress only for an assert: unused in a release build (-Werror)
  target_compile_options(zenkit PRIVATE -Wno-error=unused-variable)
endif()
target_link_libraries(${PROJECT_NAME} zenkit)

# dmusic
set(DM_BUILD_STATIC            ON  CACHE INTERNAL "")
set(DM_ENABLE_ASAN             OFF CACHE INTERNAL "")

add_subdirectory(lib/dmusic)
target_link_libraries(${PROJECT_NAME} dmusic)

# TinySoundFont
add_definitions(-DTSF_NO_STDIO)
include_directories(lib/TinySoundFont)

# Rapidjson
include_directories(lib/rapidjson/include)

# Tempest
if(WIN32)
  set(TEMPEST_BUILD_SHARED ON  CACHE INTERNAL "")
else()
  set(TEMPEST_BUILD_SHARED OFF CACHE INTERNAL "")
endif()
include(cmake/tempestpatch.cmake)
add_subdirectory(lib/Tempest/Engine)
include_directories(lib/Tempest/Engine/include)
target_link_libraries(${PROJECT_NAME} Tempest)
if(TARGET minivorbis)
  target_include_directories(${PROJECT_NAME} PRIVATE lib/Tempest/Engine/thirdparty/minivorbis)
  target_link_libraries(${PROJECT_NAME} minivorbis)
  target_compile_definitions(${PROJECT_NAME} PRIVATE OPENGOTHIC_RECORDED_MUSIC)
endif()

# zip (the target is made by ZenKit from cmake/miniz)
target_link_libraries(${PROJECT_NAME} miniz)

# JavaScript for the mods
set(QJS_ENABLE_INSTALL   OFF CACHE INTERNAL "")
set(QJS_BUILD_EXAMPLES   OFF CACHE INTERNAL "")
set(QJS_BUILD_CLI_STATIC OFF CACHE INTERNAL "")
set(QJS_BUILD_LIBC       OFF CACHE INTERNAL "")
add_subdirectory(lib/quickjs EXCLUDE_FROM_ALL)
target_link_libraries(${PROJECT_NAME} qjs)

# Dear ImGui for the menu of the mods, it is drawn with the painter of Tempest
add_library(imgui STATIC EXCLUDE_FROM_ALL
  lib/imgui/imgui.cpp lib/imgui/imgui_draw.cpp lib/imgui/imgui_tables.cpp lib/imgui/imgui_widgets.cpp)
target_include_directories(imgui PUBLIC lib/imgui)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_link_libraries(${PROJECT_NAME} imgui)

# bullet physics
set(BULLET2_MULTITHREADING       ON  CACHE INTERNAL "")
set(USE_MSVC_RUNTIME_LIBRARY_DLL ON  CACHE INTERNAL "")
set(USE_GRAPHICAL_BENCHMARK      OFF CACHE INTERNAL "")
set(BUILD_BULLET2_DEMOS          OFF CACHE INTERNAL "") # No samples
set(BUILD_OPENGL3_DEMOS          OFF CACHE INTERNAL "") # No samples
set(BUILD_UNIT_TESTS             OFF CACHE INTERNAL "") # No tests
set(BUILD_CPU_DEMOS              OFF CACHE INTERNAL "") # No samples
set(BUILD_EXTRAS                 OFF CACHE INTERNAL "") # No bugs
set(GLFW_BUILD_EXAMPLES          OFF CACHE INTERNAL "")
set(GLFW_BUILD_TESTS             OFF CACHE INTERNAL "")
set(GLFW_BUILD_DOCS              OFF CACHE INTERNAL "")
set(BUILD_BULLET3                OFF CACHE INTERNAL "") # Can use bullet2, bullet3 wants to build examples...
add_subdirectory(lib/bullet3)
if(NOT MSVC)
  target_compile_options(BulletDynamics         PRIVATE -Wno-argument-outside-range)
  target_compile_options(BulletInverseDynamics  PRIVATE -Wno-argument-outside-range)
  target_compile_options(BulletSoftBody         PRIVATE -Wno-argument-outside-range)
  target_compile_options(Bullet3Common          PRIVATE -Wno-argument-outside-range)
  target_compile_options(BulletCollision        PRIVATE -Wno-argument-outside-range)
  target_compile_options(LinearMath             PRIVATE -Wno-argument-outside-range)
endif()
if(NOT MSVC AND NOT APPLE AND NOT ${CMAKE_CXX_COMPILER_ID} MATCHES "Clang")
  target_compile_options(BulletDynamics         PRIVATE -Wno-stringop-overflow)
  target_compile_options(BulletInverseDynamics  PRIVATE -Wno-stringop-overflow)
  target_compile_options(BulletSoftBody         PRIVATE -Wno-stringop-overflow)
  target_compile_options(Bullet3Common          PRIVATE -Wno-stringop-overflow)
  target_compile_options(BulletCollision        PRIVATE -Wno-stringop-overflow)
  target_compile_options(LinearMath             PRIVATE -Wno-stringop-overflow)
endif()

include_directories(lib/bullet3/src)
target_link_libraries(${PROJECT_NAME} BulletDynamics BulletCollision LinearMath)

# script for launching in binary directory
if(WIN32)
    add_custom_command(
        TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy
        ${CMAKE_SOURCE_DIR}/scripts/Gothic2Notr.bat
        ${CMAKE_CURRENT_BINARY_DIR}/opengothic/Gothic2Notr.bat)
endif()

# in debug mode, enable sanitizers
if(${CMAKE_BUILD_TYPE} MATCHES "Debug" AND NOT ANDROID)
  add_compile_options(-fsanitize=address)
  add_compile_options(-fsanitize=leak)
  add_link_options   (-fsanitize=address)
  add_link_options   (-fsanitize=leak)
endif()

# the game
if(IOS)
  set_directory_properties("${CMAKE_SOURCE_DIR}" PROPERTIES
    PROPERTY XCODE_STARTUP_PROJECT "Gothic2Notr")
  set_target_properties(Gothic2Notr PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "Info.plist.in"
    MACOSX_BUNDLE_GUI_IDENTIFIER "opengothic.gothic2"
    MACOSX_BUNDLE_BUNDLE_VERSION 1
    MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0"
    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "iPhone Developer")
endif()

target_sources(Gothic2Notr PRIVATE game/main.cpp)
if(WIN32)
  target_sources(Gothic2Notr PRIVATE icon.rc)
endif()
target_link_libraries(Gothic2Notr PRIVATE OpenGothic)

# editor
target_sources(Spacer PRIVATE ${SPACER_SOURCES} spacer/main.cpp)
target_include_directories(Spacer PRIVATE "spacer")
target_link_libraries(Spacer PRIVATE OpenGothic SpacerAssets)

# the mods of the repository are next to the executable, so a build can be tried at once
if(NOT ANDROID AND EXISTS "${CMAKE_SOURCE_DIR}/mods")
  add_custom_command(TARGET Gothic2Notr POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/mods" "$<TARGET_FILE_DIR:Gothic2Notr>/mods")
endif()

if(ANDROID)
  add_android_apk(OpenGothic-apk
    PACKAGE_NAME org.opengothic.mobile
    # The version that the launcher compares with the release of the repository (UpdateCheck.java); the code grows with every release
    VERSION_CODE 100
    VERSION_NAME "1.0.0"
    CODE Gothic2Notr
    MANIFEST android/AndroidManifest.xml
    JAVA_DIRS android/java
    RESOURCE_DIRS android/res
    ASSET_DIRS android/launcher-assets
    # The login to Steam and the download of the games (android/java/org/opengothic/app/SteamSession.java).
    # The cryptography, the unpacking of the content (xz, zstd) and the libraries that the POM of JavaSteam only lists as runtime ones.
    DEPENDENCIES
      "in.dragonbra:javasteam:1.8.0"
      "in.dragonbra:javasteam-depotdownloader:1.8.0"
      "org.bouncycastle:bcprov-jdk18on:1.80"
      "org.tukaani:xz:1.12"
      "com.github.luben:zstd-jni:1.5.7-11@aar"
      "org.jetbrains.kotlin:kotlin-stdlib:2.2.21"
      "org.jetbrains.kotlinx:kotlinx-coroutines-core:1.10.2"
      "com.google.protobuf:protobuf-java:4.31.1"
      "com.squareup.okhttp3:okhttp:5.3.2"
      "com.squareup.okio:okio:3.16.0"
      # RAR and 7z archives of the mods from Sefaris (android/java/org/opengothic/app/SefarisArchive.java)
      "me.zhanghai.android.libarchive:library:1.1.6"
      # RAR 4 (RAR 1.5 to 4.x): the decoder of libarchive breaks some of them (WastelandMod2_PL.rar), junrar is a port of UnRAR
      "com.github.junrar:junrar:8.1.2")

  # Gothic II New Balance: the engine of the mod (the submodule nb/, the fork of OpenGothic by the author of the port of NB) changes
  # the engine in many places, so it is built as a project of its own, with its own Tempest and ZenKit, and goes into the APK as
  # libGothic2NotrNB.so next to libGothic2Notr.so (android/java/.../NbGameActivity.java, a process of its own). Without the submodule
  # (git submodule update --init --recursive nb) the APK has no New Balance and the launcher no card for it.
  if(NOT TEMPEST_ANDROID_GRADLE_BUILD AND TARGET OpenGothic-apk AND EXISTS "${CMAKE_SOURCE_DIR}/nb/lib/Tempest/Engine/CMakeLists.txt")
    include(ExternalProject)
    set(NB_JNI "${CMAKE_BINARY_DIR}/nb-jni")
    # custom GPU drivers (Turnip) in New Balance too: its Tempest (nb/lib/Tempest, the same commit as ours) gets the loader of
    # Vulkan of ours (volk, libadrenotools), patches/tempest-gpu-driver.patch as lib/Tempest; a tree that has it is left alone
    find_package(Git QUIET)
    set(NB_GPU_PATCH "${CMAKE_SOURCE_DIR}/patches/tempest-gpu-driver.patch")
    if(GIT_FOUND AND EXISTS "${NB_GPU_PATCH}" AND EXISTS "${CMAKE_SOURCE_DIR}/nb/lib/Tempest/.git")
      execute_process(
        COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace --check --reverse "${NB_GPU_PATCH}"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/nb/lib/Tempest"
        RESULT_VARIABLE NB_GPU_PATCHED OUTPUT_QUIET ERROR_QUIET)
      if(NOT NB_GPU_PATCHED EQUAL 0)
        execute_process(
          COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace "${NB_GPU_PATCH}"
          WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/nb/lib/Tempest"
          RESULT_VARIABLE NB_GPU_APPLIED ERROR_VARIABLE NB_GPU_ERROR)
        if(NB_GPU_APPLIED EQUAL 0)
          message(STATUS "New Balance: patches/tempest-gpu-driver.patch applied")
        else()
          message(WARNING "New Balance: patches/tempest-gpu-driver.patch does not apply, New Balance has no custom GPU drivers:\n${NB_GPU_ERROR}")
        endif()
      endif()
    endif()
    ExternalProject_Add(nb-engine
      SOURCE_DIR "${CMAKE_SOURCE_DIR}/nb"
      BINARY_DIR "${CMAKE_BINARY_DIR}/nb"
      CMAKE_GENERATOR "${CMAKE_GENERATOR}"
      CMAKE_ARGS
        "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
        "-DANDROID_ABI=${ANDROID_ABI}"
        "-DANDROID_PLATFORM=${ANDROID_PLATFORM}"
        "-DANDROID_STL=c++_static"
        "-DCMAKE_BUILD_TYPE=Release"
        "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
        "-DGLSLANGVALIDATOR=${GLSLANGVALIDATOR}"
        # the loader of Vulkan of nb/lib/Tempest (patches/tempest-gpu-driver.patch) takes them from our lib/
        "-DTEMPEST_VOLK_DIR=${CMAKE_SOURCE_DIR}/lib/volk"
        "-DTEMPEST_ADRENOTOOLS_DIR=${CMAKE_SOURCE_DIR}/lib/libadrenotools"
        # only the library: the APK is ours (add_android_apk of the project of NB stops at the options of the link)
        "-DTEMPEST_ANDROID_GRADLE_BUILD=ON"
      BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target Gothic2Notr
      INSTALL_COMMAND "${CMAKE_COMMAND}" -E copy <BINARY_DIR>/opengothic/libGothic2Notr.so "${NB_JNI}/${ANDROID_ABI}/libGothic2NotrNB.so"
      BUILD_ALWAYS ON
      USES_TERMINAL_BUILD ON)
    add_dependencies(OpenGothic-apk nb-engine)
    # the library is packed by Gradle like a prebuilt one (configure_file of add_android_apk writes build.gradle anew at every configure)
    file(APPEND "${CMAKE_BINARY_DIR}/OpenGothic-apk/build.gradle"
      "\n// Gothic II New Balance (CMakeLists.txt, nb-engine)\nandroid.sourceSets.main.jniLibs.srcDirs += ['${NB_JNI}']\n")
  endif()

  # Gothic 3: the Android port of matixds99/Gothic-3-Android (the submodule g3/, branch dev). It is a Tempest engine of its own that
  # reads the .pak files of Gothic 3, not an OpenGothic: it has its own main() and classes (World, Viewer, ...) that would clash with
  # ours in one library, so it is built as a project of its own (as New Balance above) and goes into the APK as libgothic3.so
  # (android/java/.../Gothic3GameActivity.java, a process of its own). It uses our Tempest (lib/Tempest, the same commit that the port
  # names, already patched by cmake/tempestpatch.cmake), so Tempest is not cloned a second time. Without the submodule
  # (git submodule update --init g3) the APK has no Gothic 3 and the launcher no card for it.
  if(NOT TEMPEST_ANDROID_GRADLE_BUILD AND TARGET OpenGothic-apk AND EXISTS "${CMAKE_SOURCE_DIR}/g3/CMakeLists.txt")
    include(ExternalProject)
    set(G3_JNI "${CMAKE_BINARY_DIR}/g3-jni")
    ExternalProject_Add(g3-engine
      SOURCE_DIR "${CMAKE_SOURCE_DIR}/g3"
      BINARY_DIR "${CMAKE_BINARY_DIR}/g3"
      CMAKE_GENERATOR "${CMAKE_GENERATOR}"
      CMAKE_ARGS
        "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
        "-DANDROID_ABI=${ANDROID_ABI}"
        "-DANDROID_PLATFORM=${ANDROID_PLATFORM}"
        "-DANDROID_STL=c++_static"
        "-DCMAKE_BUILD_TYPE=Release"
        "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
        "-DGLSLANGVALIDATOR=${GLSLANGVALIDATOR}"
        "-DG3_TEMPEST_DIR=${CMAKE_SOURCE_DIR}/lib/Tempest"
        "-DG3_TEMPEST_PATCHED=ON"
        # only the library: the APK is ours (add_android_apk of the port stops at the options of the link)
        "-DTEMPEST_ANDROID_GRADLE_BUILD=ON"
      BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target gothic3
      INSTALL_COMMAND "${CMAKE_COMMAND}" -E copy <BINARY_DIR>/gothic3/libgothic3.so "${G3_JNI}/${ANDROID_ABI}/libgothic3.so"
      BUILD_ALWAYS ON
      USES_TERMINAL_BUILD ON)
    add_dependencies(OpenGothic-apk g3-engine)
    file(APPEND "${CMAKE_BINARY_DIR}/OpenGothic-apk/build.gradle"
      "\n// Gothic 3 (CMakeLists.txt, g3-engine)\nandroid.sourceSets.main.jniLibs.srcDirs += ['${G3_JNI}']\n")
  endif()

  # Custom GPU drivers (Turnip on Adreno): the hooks of libadrenotools (lib/libadrenotools, added by Tempest) are libraries of the
  # APK of their own; the application copies them out to its files before an engine starts (android/java/.../GpuDriver.java).
  if(NOT TEMPEST_ANDROID_GRADLE_BUILD AND TARGET OpenGothic-apk AND TARGET main_hook AND TARGET hook_impl)
    set(GPU_JNI "${CMAKE_BINARY_DIR}/gpu-jni")
    add_custom_target(gpu-hooks
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${GPU_JNI}/${ANDROID_ABI}"
      COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:main_hook>" "$<TARGET_FILE:hook_impl>" "${GPU_JNI}/${ANDROID_ABI}/"
      DEPENDS main_hook hook_impl
      VERBATIM)
    add_dependencies(OpenGothic-apk gpu-hooks)
    file(APPEND "${CMAKE_BINARY_DIR}/OpenGothic-apk/build.gradle"
      "\n// hooks of libadrenotools for custom GPU drivers (CMakeLists.txt, gpu-hooks)\nandroid.sourceSets.main.jniLibs.srcDirs += ['${GPU_JNI}']\n")
  endif()
endif()

# installation
install(TARGETS Gothic2Notr Spacer DESTINATION bin)
