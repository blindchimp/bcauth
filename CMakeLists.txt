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

# Read the human-facing version from VERSION.txt (a major version only) and
# derive a full build string from git, mirroring build_appimage.sh.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION.txt" APP_VERSION_MAJOR_RAW)
string(STRIP "${APP_VERSION_MAJOR_RAW}" APP_VERSION_MAJOR)
if(APP_VERSION_MAJOR STREQUAL "")
    set(APP_VERSION_MAJOR "0")
endif()

execute_process(
    COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE APP_GIT_SHA
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(APP_GIT_SHA STREQUAL "")
    set(APP_GIT_SHA "unknown")
endif()

execute_process(
    COMMAND git rev-list --count HEAD
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE APP_VERSION_BUILD
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(APP_VERSION_BUILD STREQUAL "")
    set(APP_VERSION_BUILD "0")
endif()

set(APP_VERSION "${APP_VERSION_MAJOR}+${APP_VERSION_BUILD}-${APP_GIT_SHA}")
message(STATUS "bcauth: version ${APP_VERSION}")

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
    src/core/Secure.h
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

if(APPLE AND NOT IOS)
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
    src/app/DesktopIntegration.cpp
    src/app/DesktopIntegration.h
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

# Build as a GUI-subsystem executable on Windows so launching bcauth doesn't
# open (and keep) a console window behind the main window.
if(WIN32)
    set_target_properties(bcauth PROPERTIES WIN32_EXECUTABLE TRUE)
    # Embed the Windows icon resource so Explorer, shortcuts, and the taskbar
    # show the app icon (the Qt resource icon only covers the window itself).
    enable_language(RC)
    target_sources(bcauth PRIVATE bcauth.rc)
endif()

# Expose the version to the C++ sources at compile time.
target_compile_definitions(bcauth PRIVATE
    APP_VERSION="${APP_VERSION}"
    APP_VERSION_MAJOR="${APP_VERSION_MAJOR}"
    APP_VERSION_BUILD="${APP_VERSION_BUILD}"
    APP_GIT_SHA="${APP_GIT_SHA}"
    $<$<CONFIG:Debug>:APP_BUILD_DEBUG>
)

# Embed the application icon so the window/taskbar icon works even when the
# app is run directly (e.g. an un-integrated AppImage) rather than installed.
qt_add_resources(bcauth "appicon"
    PREFIX "/"
    FILES icon.png
)

# On iOS, Qt Multimedia uses the FFmpeg backend, but Qt's FFmpeg xcframeworks
# are not linked automatically. They must be linked and embedded in the app
# bundle explicitly or the final link fails with undefined av* symbols.
if(IOS)
    qt_add_ios_ffmpeg_libraries(bcauth)
endif()

qt_add_qml_module(bcauth
    URI BcauthApp
    VERSION 1.0
    RESOURCE_PREFIX "/qt/qml"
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
    # iOS needs its own plist entries (launch storyboard, orientations, ...).
    # Reusing the macOS one makes Xcode warn and produces an app that shows a
    # blank launch screen.
    if(IOS)
        set(BCAUTH_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist")

        # iOS app icons come from an asset catalog; it ignores .icns files.
        set(BCAUTH_IOS_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/ios/Assets.xcassets")
        set_source_files_properties("${BCAUTH_IOS_ASSETS}" PROPERTIES
            MACOSX_PACKAGE_LOCATION "Resources"
        )
        target_sources(bcauth PRIVATE "${BCAUTH_IOS_ASSETS}")
        set_target_properties(bcauth PROPERTIES
            XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon"
        )
    else()
        set(BCAUTH_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist")
    endif()

    set_target_properties(bcauth PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST "${BCAUTH_INFO_PLIST}"
        MACOSX_BUNDLE_BUNDLE_NAME bcauth
        MACOSX_BUNDLE_GUI_IDENTIFIER org.bcauth.bcauth
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    )

    if(NOT IOS)
        set_target_properties(bcauth PROPERTIES
            MACOSX_BUNDLE_ICON_FILE icon.icns
        )
    endif()

    # macOS only prompts for camera access when the bundle has a real code
    # signature that binds its Info.plist. CMake output is merely linker-signed
    # (adhoc) with the Info.plist unbound, which makes TCC refuse silently and
    # Qt logs "Access to camera not granted" without ever showing a prompt.
    # Not for iOS: Xcode signs the app during the build, and
    # $<TARGET_BUNDLE_DIR> does not expand correctly with the Xcode generator.
    if(NOT IOS)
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
endif()

if(ANDROID)
    set_target_properties(bcauth PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/android
    )
endif()

include(CTest)
# Xcode requires every target to have a bundle identifier when building for
# iOS, and a console test executable cannot run on iOS anyway. Only generate
# the tests for desktop builds.
if(BUILD_TESTING AND NOT IOS)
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

# The emergency CLI is a small, Qt-free POSIX executable, so it is useful on
# Linux and macOS desktop. Cross builds for iOS/Android have no shell to run it
# in (and Xcode requires a bundle id for every target), so skip them there.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR (APPLE AND NOT IOS))
    option(BCAUTH_CLI_STATIC "Link bcauth-cli's dependencies statically" ON)

    set(BCAUTH_SQLITE3_LIBRARY)
    set(BCAUTH_SQLITE3_INCLUDE_DIR)
    if(BCAUTH_CLI_STATIC)
        set(_bcauth_sqlite_hints)
        if(APPLE)
            # macOS cannot produce a fully static executable (no static
            # libSystem), but a static SQLite3 still keeps the CLI independent
            # of Homebrew's shared libraries at runtime. Homebrew is the usual
            # place a static libsqlite3.a lives on macOS.
            find_program(BCAUTH_BREW_EXECUTABLE NAMES brew)
            if(BCAUTH_BREW_EXECUTABLE)
                execute_process(
                    COMMAND "${BCAUTH_BREW_EXECUTABLE}" --prefix sqlite
                    OUTPUT_VARIABLE _bcauth_sqlite_prefix
                    OUTPUT_STRIP_TRAILING_WHITESPACE
                    ERROR_QUIET
                )
                if(_bcauth_sqlite_prefix)
                    list(APPEND _bcauth_sqlite_hints "${_bcauth_sqlite_prefix}/lib")
                endif()
            endif()
        endif()
        find_library(BCAUTH_SQLITE3_STATIC NAMES libsqlite3.a
            HINTS ${_bcauth_sqlite_hints})
        if(BCAUTH_SQLITE3_STATIC)
            set(BCAUTH_SQLITE3_LIBRARY "${BCAUTH_SQLITE3_STATIC}")
            if(APPLE AND _bcauth_sqlite_prefix)
                set(BCAUTH_SQLITE3_INCLUDE_DIR "${_bcauth_sqlite_prefix}/include")
            endif()
        elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            message(FATAL_ERROR
                "BCAUTH_CLI_STATIC is ON but libsqlite3.a was not found. "
                "Install a static SQLite3 or set BCAUTH_CLI_STATIC=OFF.")
        endif()
    endif()

    if(NOT BCAUTH_SQLITE3_LIBRARY)
        # Shared SQLite is always present on macOS; on Linux this is the
        # explicit non-static choice.
        find_package(SQLite3 REQUIRED)
        set(BCAUTH_SQLITE3_LIBRARY SQLite::SQLite3)
    endif()

    add_executable(bcauth-cli
        src/cli/main.cpp
        src/cli/OtpGenerator.cpp
        src/cli/Terminal.cpp
        src/cli/VaultReader.cpp
    )
    target_include_directories(bcauth-cli PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${BCAUTH_SQLITE3_INCLUDE_DIR}
    )
    target_link_libraries(bcauth-cli
        PRIVATE
            bcauth_argon2
            bcauth_crypto8
            ${BCAUTH_SQLITE3_LIBRARY}
    )

    # -static and the GCC-only flags below do not exist on macOS: Apple does
    # not ship static system libraries. There the CLI is as self-contained as
    # the platform allows (crypto8/argon2/SQLite3 are linked statically) and
    # only depends on libSystem/libc++, which are always on the machine.
    if(BCAUTH_CLI_STATIC AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries(bcauth-cli PRIVATE m dl pthread)
        target_link_options(bcauth-cli PRIVATE
            -static -static-libgcc -static-libstdc++ -no-pie
        )
    endif()
endif()

install(TARGETS bcauth
    BUNDLE DESTINATION .
    # On Android the app is built as a MODULE (shared) library, which needs a
    # LIBRARY destination; without one CMake errors during configure.
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION bin
)
if(TARGET bcauth-cli)
    install(TARGETS bcauth-cli RUNTIME DESTINATION bin)
endif()
