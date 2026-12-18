cmake_minimum_required(VERSION 3.21)
project(Zabot VERSION 0.6.4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Svg Sql Network WebEngineQuick PdfQuick)
find_package(OpenSSL REQUIRED)
qt_standard_project_setup(REQUIRES 6.5)

set(ZABOT_SOURCES
    src/main.cpp
    src/core/AcpClient.h
    src/core/AcpClient.cpp
    src/core/AppItems.h
    src/core/AppItems.cpp
    src/core/Bots.h
    src/core/Bots.cpp
    src/core/Chat.h
    src/core/Chat.cpp
    src/core/Features.h
    src/core/Features.cpp
    src/core/ImageProviders.h
    src/core/ImageProviders.cpp
    src/core/MarkdownSupport.h
    src/core/MarkdownSupport.cpp
    src/core/Util.h
)

qt_add_executable(zabot ${ZABOT_SOURCES})

file(GLOB_RECURSE ZABOT_QML_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/qml/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/qml/*.js)
set_source_files_properties(ui/qml/theme/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(${ZABOT_QML_FILES} PROPERTIES QT_QML_SKIP_CACHEGEN TRUE)

qt_add_qml_module(zabot
    URI Zabot
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    QML_FILES ${ZABOT_QML_FILES}
)

file(GLOB_RECURSE ZABOT_ASSETS
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/*.svg
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/*.json
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/*.html)
qt_add_resources(zabot "zabot_assets"
    PREFIX "/assets"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets"
    FILES ${ZABOT_ASSETS}
)

target_link_libraries(zabot PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Svg
    Qt6::Sql
    Qt6::Network
    Qt6::WebEngineQuick
    Qt6::PdfQuick
    OpenSSL::Crypto
    util
)

install(TARGETS zabot BUNDLE DESTINATION . RUNTIME DESTINATION bin)
