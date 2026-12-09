cmake_minimum_required(VERSION 3.20)

add_library(estagigram_core STATIC
    src/Json.cpp
    src/Database.cpp
    src/EntityFormatter.cpp
    src/RetryPolicy.cpp
    src/CacheManager.cpp
    src/OutboxManager.cpp
    src/IpcFraming.cpp
    src/IpcServer.cpp
    src/IpcClientSync.cpp
    src/Mp4Probe.cpp
    src/MediaCodecs.cpp
    src/ShortcutRouter.cpp
    src/HubMapper.cpp
)

add_library(estagigram::core ALIAS estagigram_core)

target_compile_features(estagigram_core PUBLIC cxx_std_20)

target_include_directories(estagigram_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${ESTAGIGRAM_GENERATED_DIR}"
)

if(QNX OR CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_link_libraries(estagigram_core PUBLIC
        sqlite3
        z
        socket
        m
    )
    if(ESTAGIGRAM_BB10_PREFIX)
        if(EXISTS "${ESTAGIGRAM_BB10_PREFIX}/include/opus/opus.h" AND EXISTS "${ESTAGIGRAM_BB10_PREFIX}/lib/libopus.a" AND EXISTS "${ESTAGIGRAM_BB10_PREFIX}/lib/libogg.a")
            target_compile_definitions(estagigram_core PUBLIC ESTAGIGRAM_HAVE_OPUS=1)
            target_include_directories(estagigram_core PUBLIC "${ESTAGIGRAM_BB10_PREFIX}/include")
            target_link_libraries(estagigram_core PUBLIC
                "${ESTAGIGRAM_BB10_PREFIX}/lib/libopus.a"
                "${ESTAGIGRAM_BB10_PREFIX}/lib/libogg.a"
            )
        endif()
        if(EXISTS "${ESTAGIGRAM_BB10_PREFIX}/include/webp/decode.h" AND EXISTS "${ESTAGIGRAM_BB10_PREFIX}/lib/libwebp.a")
            target_compile_definitions(estagigram_core PUBLIC ESTAGIGRAM_HAVE_WEBP=1)
            target_include_directories(estagigram_core PUBLIC "${ESTAGIGRAM_BB10_PREFIX}/include")
            target_link_libraries(estagigram_core PUBLIC "${ESTAGIGRAM_BB10_PREFIX}/lib/libwebp.a")
            if(EXISTS "${ESTAGIGRAM_BB10_PREFIX}/lib/libsharpyuv.a")
                target_link_libraries(estagigram_core PUBLIC "${ESTAGIGRAM_BB10_PREFIX}/lib/libsharpyuv.a")
            endif()
        endif()
    endif()
else()
    find_package(Threads REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)
    pkg_check_modules(ZLIB REQUIRED IMPORTED_TARGET zlib)
    target_link_libraries(estagigram_core PUBLIC
        Threads::Threads
        PkgConfig::SQLITE3
        PkgConfig::ZLIB
    )

    pkg_check_modules(OPUS IMPORTED_TARGET opus ogg)
    if(OPUS_FOUND)
        target_compile_definitions(estagigram_core PUBLIC ESTAGIGRAM_HAVE_OPUS=1)
        target_link_libraries(estagigram_core PUBLIC PkgConfig::OPUS)
    endif()

    pkg_check_modules(WEBP IMPORTED_TARGET libwebp)
    if(WEBP_FOUND)
        target_compile_definitions(estagigram_core PUBLIC ESTAGIGRAM_HAVE_WEBP=1)
        target_link_libraries(estagigram_core PUBLIC PkgConfig::WEBP)
    endif()
endif()
