cmake_minimum_required(VERSION 3.13)
project(fcitx5-moqi VERSION 0.1.0 LANGUAGES CXX)

# ------------------------------------------------------------------ 依赖布局 --
# 引擎核心（候选重排 / 短窗连贯 / 错字记忆）：extern/moqi-engine-core
# submodule（静态库，与 moqi-im-windows / moqi-daemon 共享同一份调优参数）。
# jsoncpp：extern/jsoncpp submodule（jidzhang/jsoncpp，与 engine-core 消费者约定一致）。
# librime：随包发布的 librime.so，运行时 dlopen（moqi_rime_linux.h）。
set(MOQI_ENGINE_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/extern/moqi-engine-core" CACHE PATH "moqi-engine-core dir")
set(MOQI_JSONCPP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/extern/jsoncpp" CACHE PATH "jsoncpp dir")
# librime fork 源码路径（编译期 include rime_api.h；运行时 dlopen，无链接依赖）
set(MOQI_RIME_INC "${CMAKE_CURRENT_SOURCE_DIR}/../librime/src" CACHE PATH "librime src dir for rime_api.h")

set(MOQI_VERSION ${PROJECT_VERSION})

# 随包 librime/数据落位（开发期用构建产物；打包时指向 deb 目标路径）。
set(MOQI_RIME_LIB_BUILD "" CACHE FILEPATH "librime.so to embed for dev/runtime lookup")
set(MOQI_RIME_DATA_BUILD "" CACHE PATH "rime shared data dir (rime-frost) for dev")

# ------------------------------------------------------------------ jsoncpp --
set(JSONCPP_WITH_TESTS OFF CACHE BOOL "" FORCE)
set(JSONCPP_WITH_POST_BUILD_UNITTEST OFF CACHE BOOL "" FORCE)
# 本目标自身是 MODULE（.so），静态库必须以 PIC 编译。
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_subdirectory("${MOQI_JSONCPP_DIR}" jsoncpp EXCLUDE_FROM_ALL)

# ------------------------------------------------------------ engine-core --
# jsoncpp 由本宿主提供（engine-core 约定的接口目标名）。
add_library(moqi_engine_core::jsoncpp ALIAS jsoncpp_static)
add_subdirectory("${MOQI_ENGINE_CORE_DIR}" moqi-engine-core EXCLUDE_FROM_ALL)

# ------------------------------------------------------------------- addon --
find_package(Fcitx5Core REQUIRED)
find_package(Fcitx5Utils REQUIRED)
find_package(Threads REQUIRED)
include("${FCITX_INSTALL_CMAKECONFIG_DIR}/Fcitx5Utils/Fcitx5CompilerSettings.cmake")

add_library(fcitx5-moqi MODULE
  src/moqiengine.cpp
  src/moqicandidate.cpp
  src/moqicandidate.h
  src/moqiengine.h
  src/enginecore.cpp
  src/enginecore.h
  src/moqi_rime_linux.h
)
target_include_directories(fcitx5-moqi PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${MOQI_RIME_INC}"
)
target_compile_definitions(fcitx5-moqi PRIVATE
  MOQI_FCITX_VERSION="${PROJECT_VERSION}"
  MOQI_RIME_LIB_BUILD="${MOQI_RIME_LIB_BUILD}"
  MOQI_RIME_DATA_BUILD="${MOQI_RIME_DATA_BUILD}"
)
target_link_libraries(fcitx5-moqi PRIVATE Fcitx5::Core moqi::engine_core ${CMAKE_DL_LIBS} Threads::Threads)

# ------------------------------------------------------------------ install --
set(MOQI_FCITX_LIBDIR "${FCITX_INSTALL_ADDONDIR}" CACHE PATH "fcitx5 addon install dir")
set(MOQI_FCITX_DATADIR "${CMAKE_INSTALL_FULL_DATADIR}/fcitx5" CACHE PATH "fcitx5 data dir")

configure_file(data/moqi.conf.in moqi.conf @ONLY)
configure_file(data/moqi-inputmethod.conf.in moqi-inputmethod.conf @ONLY)

install(TARGETS fcitx5-moqi DESTINATION "${MOQI_FCITX_LIBDIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/moqi.conf"
        DESTINATION "${MOQI_FCITX_DATADIR}/addon")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/moqi-inputmethod.conf"
        DESTINATION "${MOQI_FCITX_DATADIR}/inputmethod")
