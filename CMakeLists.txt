cmake_minimum_required(VERSION 3.21)

project(BatDownloader
    VERSION 0.1.0
    DESCRIPTION "Gestor de descargas con navegador integrado"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Tipo de compilación" FORCE)
endif()

option(BATDOWNLOADER_TESTS "Compilar las pruebas (tests/)" ON)

# --- Qt 6 -------------------------------------------------------------------
# WebEngine: el navegador integrado (Cloudflare, captchas, filecrypt, hosters gratis)
find_package(Qt6 6.2 REQUIRED COMPONENTS Core Gui Widgets Network WebEngineCore WebEngineWidgets)

# --- Ejecutable -------------------------------------------------------------
set(BATDOWNLOADER_SOURCES
    src/app/main.cpp
    src/app/MainWindow.h                src/app/MainWindow.cpp
    src/app/Theme.h                     src/app/Theme.cpp
    src/app/SingleInstance.h            src/app/SingleInstance.cpp
    src/app/Language.h                  src/app/Language.cpp
    src/app/Settings.h                  src/app/Settings.cpp

    src/core/LinkUtils.h                src/core/LinkUtils.cpp
    src/core/Crc32.h                    src/core/Crc32.cpp
    src/core/DownloadLink.h             src/core/DownloadLink.cpp
    src/core/PackageModel.h             src/core/PackageModel.cpp
    src/core/Net.h                      src/core/Net.cpp
    src/core/SpeedLimiter.h             src/core/SpeedLimiter.cpp
    src/core/DownloadTask.h
    src/core/HttpDownloadTask.h         src/core/HttpDownloadTask.cpp
    src/core/ProcessDownloadTask.h      src/core/ProcessDownloadTask.cpp
    src/core/DownloadManager.h          src/core/DownloadManager.cpp
    src/core/QueueStore.h               src/core/QueueStore.cpp
    src/core/ClipboardMonitor.h         src/core/ClipboardMonitor.cpp

    src/plugins/Plugin.h
    src/plugins/PluginRegistry.h        src/plugins/PluginRegistry.cpp
    src/plugins/DirectHttpPlugin.h      src/plugins/DirectHttpPlugin.cpp
    src/plugins/GofilePlugin.h          src/plugins/GofilePlugin.cpp
    src/plugins/PixeldrainPlugin.h      src/plugins/PixeldrainPlugin.cpp
    src/plugins/MegaCrypto.h            src/plugins/MegaCrypto.cpp
    src/plugins/MegaPlugin.h            src/plugins/MegaPlugin.cpp
    src/plugins/OneFichierPlugin.h      src/plugins/OneFichierPlugin.cpp
    src/plugins/JCoreBoxPlugin.h        src/plugins/JCoreBoxPlugin.cpp
    src/plugins/MediafirePlugin.h       src/plugins/MediafirePlugin.cpp
    src/plugins/BrowserHosterPlugin.h   src/plugins/BrowserHosterPlugin.cpp
    src/plugins/MediaPlugin.h           src/plugins/MediaPlugin.cpp

    src/decrypter/FilecryptPlugin.h     src/decrypter/FilecryptPlugin.cpp
    src/decrypter/DlcContainer.h        src/decrypter/DlcContainer.cpp
    src/decrypter/DlcService.cpp
    src/decrypter/ClickNLoadServer.h    src/decrypter/ClickNLoadServer.cpp
    src/decrypter/LinkCrawler.h         src/decrypter/LinkCrawler.cpp

    src/browser/BrowserService.h        src/browser/BrowserService.cpp
    src/browser/BrowserTab.h            src/browser/BrowserTab.cpp
    src/browser/BrowserDownloadTask.h   src/browser/BrowserDownloadTask.cpp

    src/social/Accounts.h               src/social/Accounts.cpp
    src/social/MediaExtractor.h         src/social/MediaExtractor.cpp
    src/social/SocialTab.h              src/social/SocialTab.cpp

    src/extract/ToolManager.h           src/extract/ToolManager.cpp
    src/extract/ExtractionManager.h     src/extract/ExtractionManager.cpp

    src/ui/PackageView.h                src/ui/PackageView.cpp
    src/ui/ProgressDelegate.h           src/ui/ProgressDelegate.cpp
    src/ui/AddLinksDialog.h             src/ui/AddLinksDialog.cpp
    src/ui/InfoPanel.h                  src/ui/InfoPanel.cpp
    src/ui/TaskbarProgress.h            src/ui/TaskbarProgress.cpp
    src/ui/Toast.h                      src/ui/Toast.cpp
    src/ui/SettingsPage.h               src/ui/SettingsPage.cpp
    src/ui/FaviconCache.h               src/ui/FaviconCache.cpp

    src/third_party/Aes128.h            src/third_party/Aes128.cpp
)

# Icono: recurso Qt para la ventana y, en Windows, icono del propio .exe
list(APPEND BATDOWNLOADER_SOURCES assets/batdownloader.qrc)
if(WIN32)
    list(APPEND BATDOWNLOADER_SOURCES assets/batdownloader.rc)
endif()

add_executable(BatDownloader ${BATDOWNLOADER_SOURCES})

set_target_properties(BatDownloader PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON)

target_include_directories(BatDownloader PRIVATE src)

target_compile_definitions(BatDownloader PRIVATE
    BATDOWNLOADER_VERSION="${PROJECT_VERSION}"
    QT_NO_KEYWORDS)

target_link_libraries(BatDownloader PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::WebEngineCore Qt6::WebEngineWidgets)

if(WIN32)
    # ITaskbarList3 (progreso en la barra de tareas)
    target_link_libraries(BatDownloader PRIVATE ole32)
endif()

if(MSVC)
    target_compile_options(BatDownloader PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(BatDownloader PRIVATE -Wall -Wextra)
endif()

install(TARGETS BatDownloader
    RUNTIME DESTINATION bin
    BUNDLE DESTINATION .)

if(UNIX AND NOT APPLE)
    install(FILES assets/batdownloader.desktop DESTINATION share/applications)
    install(FILES assets/logo.png
        DESTINATION share/icons/hicolor/256x256/apps
        RENAME batdownloader.png)
endif()

# --- Pruebas ----------------------------------------------------------------
# Solo las partes sin interfaz ni red: AES de Click'n'Load, CRC32/SFV y la
# agrupación de enlaces y volúmenes de archivos comprimidos.
if(BATDOWNLOADER_TESTS)
    find_package(Qt6 COMPONENTS Test QUIET)
    if(Qt6Test_FOUND)
        enable_testing()
        add_executable(batdownloader_tests
            tests/test_core.cpp
            src/core/LinkUtils.cpp
            src/core/Crc32.cpp
            src/decrypter/DlcContainer.cpp
            src/plugins/MegaCrypto.cpp
            src/third_party/Aes128.cpp)
        target_include_directories(batdownloader_tests PRIVATE src)
        target_compile_definitions(batdownloader_tests PRIVATE QT_NO_KEYWORDS)
        target_link_libraries(batdownloader_tests PRIVATE Qt6::Core Qt6::Test)
        if(MSVC)
            target_compile_options(batdownloader_tests PRIVATE /utf-8)
        endif()
        add_test(NAME batdownloader_tests COMMAND batdownloader_tests)
    endif()
endif()
