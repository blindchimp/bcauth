cmake_minimum_required(VERSION 3.21)

project(bcauth VERSION 0.1 LANGUAGES C CXX)

option(BCAUTH_USE_CCACHE "Use ccache for compilation when available" ON)
if(BCAUTH_USE_CCACHE)
    find_program(BCAUTH_CCACHE_EXECUTABLE NAMES ccache ccache.exe)
    if(BCAUTH_CCACHE_EXECUTABLE)
        set(CMAKE_C_COMPILER_LAUNCHER "${BCAUTH_CCACHE_EXECUTABLE}")
        set(CMAKE_CXX_COMPILER_LAUNCHER "${BCAUTH_CCACHE_EXECUTABLE}")
        message(STATUS "bcauth: using ccache at ${BCAUTH_CCACHE_EXECUTABLE}")
    endif()
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Qt Protobuf needs the protobuf compiler at configure time, so look for it
# before find_package(Qt6) reports a confusing missing Qt6ProtobufTools error.
find_program(BCAUTH_PROTOC_EXECUTABLE NAMES protoc protoc.exe
    HINTS
        "$ENV{Protobuf_ROOT}/bin"
        "$ENV{PROTOC_ROOT}/bin"
)
if(NOT BCAUTH_PROTOC_EXECUTABLE)
    message(FATAL_ERROR
        "protoc was not found. Qt Protobuf needs the protobuf compiler at build time. "
        "Install protobuf-compiler or put protoc in PATH.")
endif()

# Let Qt's FindWrapProtoc use the same hinted installation.
if(NOT DEFINED protobuf_ROOT AND DEFINED ENV{Protobuf_ROOT})
    set(protobuf_ROOT "$ENV{Protobuf_ROOT}")
endif()

find_package(Qt6 6.12 REQUIRED COMPONENTS
    Core
    Gui
    Qml
    Quick
    QuickControls2
    Sql
    Multimedia
    Protobuf
    Concurrent
    Test
)
find_package(Threads REQUIRED)

qt_standard_project_setup()

# Opt in to the current Qt CMake policy defaults; without these, configure
# prints dev warnings for every policy Qt expects new projects to set.
qt_policy(SET QTP0001 NEW) # QML module resource prefix is ":/qt/qml/"
qt_policy(SET QTP0002 NEW) # Android deployment paths must be valid JSON strings
qt_policy(SET QTP0004 NEW) # generate a qmldir for each directory with QML files

# Crypto++ (crypto8) normally lives under the user's home directory. HOME is a
# POSIX variable; on Windows fall back to USERPROFILE.
if(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
    set(_bcauth_home_dir "$ENV{HOME}/git")
else()
    set(_bcauth_home_dir "$ENV{USERPROFILE}")
endif()

set(BCAUTH_CRYPTO8_DIR
    "${_bcauth_home_dir}/dwyco/bld/crypto8"
    CACHE PATH "Directory containing the dwyco Crypto++ (crypto8) sources")
unset(_bcauth_home_dir)

include(cmake/Crypto8.cmake)
include(cmake/Argon2.cmake)
include(cmake/ZXing.cmake)

add_library(bcauth_core STATIC
    src/core/Account.cpp
    src/core/Aead.cpp
    src/core/Base32.cpp
    src/core/Kdf.cpp
    src/core/MigrationParser.cpp
    src/core/Otp.cpp
    src/core/QrDecoder.cpp
    src/core/VaultStore.cpp
)

target_include_directories(bcauth_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(bcauth_core
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Sql
        Qt6::Protobuf
        bcauth_crypto8
        bcauth_argon2
        ZXing
        Threads::Threads
)

qt_add_protobuf(bcauth_core
    PROTO_FILES
        proto/migration.proto
)

if(APPLE)
    set(BCAUTH_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/macos/icon.icns")
    set_source_files_properties("${BCAUTH_APP_ICON}" PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources"
    )
endif()

qt_add_executable(bcauth
    src/main.cpp
    src/app/AccountModel.cpp
    src/app/AccountModel.h
    src/app/AppController.cpp
    src/app/AppController.h
    src/app/ClipboardGuard.cpp
    src/app/ClipboardGuard.h
    ${BCAUTH_APP_ICON}
)

target_link_libraries(bcauth
    PRIVATE
        bcauth_core
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::Multimedia
        Qt6::Concurrent
)

qt_add_qml_module(bcauth
    URI BcauthApp
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/VaultLocationPage.qml
        qml/CreateVaultPage.qml
        qml/UnlockPage.qml
        qml/AccountsPage.qml
        qml/AddAccountPage.qml
        qml/SettingsPage.qml
)

if(APPLE)
    set_target_properties(bcauth PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist
        MACOSX_BUNDLE_ICON_FILE icon.icns
        MACOSX_BUNDLE_BUNDLE_NAME bcauth
        MACOSX_BUNDLE_GUI_IDENTIFIER org.bcauth.bcauth
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    )

    # macOS only prompts for camera access when the bundle has a real code
    # signature that binds its Info.plist. CMake output is merely linker-signed
    # (adhoc) with the Info.plist unbound, which makes TCC refuse silently and
    # Qt logs "Access to camera not granted" without ever showing a prompt.
    set(BCAUTH_CODESIGN_IDENTITY "-" CACHE STRING
        "Codesign identity for the macOS app bundle ('-' for ad-hoc, empty to skip signing)")
    if(BCAUTH_CODESIGN_IDENTITY)
        add_custom_command(TARGET bcauth POST_BUILD
            COMMAND codesign --force --sign "${BCAUTH_CODESIGN_IDENTITY}"
                    --timestamp=none "$<TARGET_BUNDLE_DIR:bcauth>"
            COMMENT "Signing bcauth.app so macOS can request camera access"
            VERBATIM)
    endif()
endif()

if(ANDROID)
    set_target_properties(bcauth PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/android
    )
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(bcauth_tests
        tests/test_core.cpp
    )
    target_link_libraries(bcauth_tests
        PRIVATE
            bcauth_core
            Qt6::Test
    )
    add_test(NAME bcauth_tests COMMAND bcauth_tests)
endif()

install(TARGETS bcauth
    BUNDLE DESTINATION .
    # On Android the app is built as a MODULE (shared) library, which needs a
    # LIBRARY destination; without one CMake errors during configure.
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION bin
)
