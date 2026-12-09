cmake_minimum_required(VERSION 3.20)
project(Estagigram VERSION 1.0.0 LANGUAGES C CXX)

option(ESTAGIGRAM_BUILD_CORE "Build portable C++20 core library" ON)
option(ESTAGIGRAM_BUILD_ENGINE "Build headless estagigramd daemon" ON)
option(ESTAGIGRAM_BUILD_UI "Build BlackBerry 10 Cascades UI shared library" OFF)
option(ESTAGIGRAM_BUILD_TESTS "Build automated host test suite" ON)
option(ESTAGIGRAM_ENABLE_TDLIB "Link official TDLib JSON client into estagigramd" OFF)

set(ESTAGIGRAM_BB10_PREFIX "" CACHE PATH "Optional prefix of cross-compiled ARMv7 dependencies (OpenSSL, TDLib, Opus, WebP)")

# Carrega credenciais externas fora do Git se presentes (config/telegram_api.local.cmake ou ENV)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/config/telegram_api.local.cmake")
    include("${CMAKE_CURRENT_SOURCE_DIR}/config/telegram_api.local.cmake")
endif()

if(NOT DEFINED ESTAGIGRAM_API_ID AND DEFINED ENV{ESTAGIGRAM_API_ID})
    set(ESTAGIGRAM_API_ID "$ENV{ESTAGIGRAM_API_ID}")
endif()
if(NOT DEFINED ESTAGIGRAM_API_HASH AND DEFINED ENV{ESTAGIGRAM_API_HASH})
    set(ESTAGIGRAM_API_HASH "$ENV{ESTAGIGRAM_API_HASH}")
endif()
if(NOT DEFINED ESTAGIGRAM_API_ID OR "${ESTAGIGRAM_API_ID}" STREQUAL "")
    set(ESTAGIGRAM_API_ID "0")
endif()
if(NOT DEFINED ESTAGIGRAM_API_HASH)
    set(ESTAGIGRAM_API_HASH "")
endif()
if(DEFINED ENV{ESTAGIGRAM_USE_TEST_DC} AND "$ENV{ESTAGIGRAM_USE_TEST_DC}" STREQUAL "1")
    set(ESTAGIGRAM_USE_TEST_DC ON)
endif()

# Gera SchemaSql.hpp diretamente de docs/05-modelo-dados-sqlite.sql (fonte unica de verdade)
set(ESTAGIGRAM_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${ESTAGIGRAM_GENERATED_DIR}/estagigram/core")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/docs/05-modelo-dados-sqlite.sql" ESTAGIGRAM_RAW_SCHEMA_SQL)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/core/cmake/SchemaSql.hpp.in"
    "${ESTAGIGRAM_GENERATED_DIR}/estagigram/core/SchemaSql.hpp"
    @ONLY
)

if(ESTAGIGRAM_BUILD_CORE)
    add_subdirectory(core)
endif()

if(ESTAGIGRAM_BUILD_ENGINE)
    add_subdirectory(engine)
endif()

if(ESTAGIGRAM_BUILD_UI)
    add_subdirectory(ui)
endif()

if(ESTAGIGRAM_BUILD_TESTS AND NOT QNX AND NOT CMAKE_SYSTEM_NAME STREQUAL "QNX" AND NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
    enable_testing()
    add_subdirectory(tests)
endif()
