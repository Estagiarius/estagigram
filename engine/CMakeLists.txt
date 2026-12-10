cmake_minimum_required(VERSION 3.20)

add_library(estagigram_engine_lib STATIC
    src/EngineApp.cpp
    src/MockTelegramBackend.cpp
    src/TdlibTranslator.cpp
    src/TdlibBackend.cpp
    src/HubUdsQnx.cpp
    src/HubUdsMock.cpp
    src/BpsNavigatorQnx.cpp
)

add_library(estagigram::engine ALIAS estagigram_engine_lib)

target_include_directories(estagigram_engine_lib
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(estagigram_engine_lib
    PUBLIC
        estagigram::core
)

target_compile_definitions(estagigram_engine_lib
    PUBLIC
        ESTAGIGRAM_API_ID_VALUE=${ESTAGIGRAM_API_ID}
        ESTAGIGRAM_API_HASH_VALUE="${ESTAGIGRAM_API_HASH}"
        $<$<BOOL:${ESTAGIGRAM_USE_TEST_DC}>:ESTAGIGRAM_USE_TEST_DC_VALUE=1>
)

if(ESTAGIGRAM_ENABLE_TDLIB)
    target_compile_definitions(estagigram_engine_lib PUBLIC ESTAGIGRAM_ENABLE_TDLIB=1 TDJSON_STATIC_DEFINE=1)
    if(ESTAGIGRAM_BB10_PREFIX AND EXISTS "${ESTAGIGRAM_BB10_PREFIX}/lib/cmake/Td/TdConfig.cmake")
        target_include_directories(estagigram_engine_lib PRIVATE "${ESTAGIGRAM_BB10_PREFIX}/include")
        set(OPENSSL_ROOT_DIR "${ESTAGIGRAM_BB10_PREFIX}")
        set(OPENSSL_INCLUDE_DIR "${ESTAGIGRAM_BB10_PREFIX}/include")
        set(OPENSSL_CRYPTO_LIBRARY "${ESTAGIGRAM_BB10_PREFIX}/lib/libcrypto.a")
        set(OPENSSL_SSL_LIBRARY "${ESTAGIGRAM_BB10_PREFIX}/lib/libssl.a")
        find_package(Td CONFIG REQUIRED PATHS "${ESTAGIGRAM_BB10_PREFIX}/lib/cmake/Td" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
        target_link_libraries(estagigram_engine_lib PUBLIC
            Td::TdJsonStatic
            "${ESTAGIGRAM_BB10_PREFIX}/lib/libssl.a"
            "${ESTAGIGRAM_BB10_PREFIX}/lib/libcrypto.a"
            z
            socket
            m
        )
    elseif(ESTAGIGRAM_BB10_PREFIX AND EXISTS "${ESTAGIGRAM_BB10_PREFIX}/lib/libtdjson_static.a")
        target_include_directories(estagigram_engine_lib PRIVATE "${ESTAGIGRAM_BB10_PREFIX}/include")
        file(GLOB ESTAGIGRAM_TD_LIBS "${ESTAGIGRAM_BB10_PREFIX}/lib/libtd*.a")
        target_link_libraries(estagigram_engine_lib PUBLIC
            -Wl,--start-group
            ${ESTAGIGRAM_TD_LIBS}
            -Wl,--end-group
            "${ESTAGIGRAM_BB10_PREFIX}/lib/libssl.a"
            "${ESTAGIGRAM_BB10_PREFIX}/lib/libcrypto.a"
            z
            socket
            m
        )
    else()
        find_package(Td REQUIRED)
        target_link_libraries(estagigram_engine_lib PUBLIC Td::TdJsonStatic)
    endif()
endif()

if(QNX OR CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_link_libraries(estagigram_engine_lib PUBLIC bps)
endif()

add_executable(estagigramd
    src/main.cpp
)

target_link_libraries(estagigramd PRIVATE estagigram::engine)
