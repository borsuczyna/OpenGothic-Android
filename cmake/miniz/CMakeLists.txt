# miniz of OpenGothic (lib/miniz) for ZenKit and the game: ZenKit adds this folder in place of its download
# (FETCHCONTENT_SOURCE_DIR_MINIZ in CMakeLists.txt), for the packed volumes of Union.
add_library(miniz STATIC EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/../../lib/miniz/miniz.h" "${CMAKE_CURRENT_LIST_DIR}/../../lib/miniz/miniz.c")
target_include_directories(miniz PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../../lib/miniz")
target_compile_definitions(miniz PUBLIC MINIZ_NO_STDIO)
