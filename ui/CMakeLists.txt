cmake_minimum_required(VERSION 3.20)

include(BB10Qt4)

set(UI_MOC_HEADERS
    src/IpcClient.hpp
    src/LocalDbReader.hpp
    src/ChatListModel.hpp
    src/MessageListModel.hpp
    src/Controllers.hpp
    src/KeyboardShortcutFilter.hpp
    src/ApplicationUI.hpp
)

qt4_wrap_cpp(UI_MOC_SOURCES ${UI_MOC_HEADERS})

add_executable(estagigram
    src/main.cpp
    src/IpcClient.cpp
    src/LocalDbReader.cpp
    src/ChatListModel.cpp
    src/MessageListModel.cpp
    src/Controllers.cpp
    src/KeyboardShortcutFilter.cpp
    src/ApplicationUI.cpp
    ../core/src/Mp4Probe.cpp
    ../core/src/ShortcutRouter.cpp
    ${UI_MOC_SOURCES}
)

target_include_directories(estagigram PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../core/include"
    "/opt/bb10-sdk/target/qnx6/usr/include/qt4/QtNetwork"
    "/opt/bb10-sdk/target/qnx6/usr/include/qt4/QtSql"
    "/opt/bb10-sdk/target/qnx6/usr/include/qt4/QtGui"
)

target_link_libraries(estagigram PRIVATE
    bbcascades
    bbcascadespickers
    bbdata
    bbdevice
    bbmultimedia
    bbplatform
    bbsystem
    bb
    QtDeclarative
    QtSql
    QtNetwork
    QtGui
    QtCore
    sqlite3
    socket
    bps
)
