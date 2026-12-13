cmake_minimum_required(VERSION 3.21)
project(Oxygen VERSION 0.1.1 LANGUAGES CXX)

set(OXYGEN_VERSION "${PROJECT_VERSION}")
if(NOT "$ENV{OXYGEN_RELEASE_VERSION}" STREQUAL "")
    set(OXYGEN_VERSION "$ENV{OXYGEN_RELEASE_VERSION}")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
    set(OXYGEN_CCACHE_DIR "${CMAKE_BINARY_DIR}/.ccache" CACHE PATH "C++ compiler cache directory")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CMAKE_COMMAND};-E;env;CCACHE_DIR=${OXYGEN_CCACHE_DIR};${CCACHE_PROGRAM}")
endif()
find_package(LibArchive REQUIRED)
find_package(libssh 0.12 CONFIG REQUIRED)
find_path(VTERM_INCLUDE_DIR vterm.h REQUIRED)
find_library(VTERM_LIBRARY NAMES vterm REQUIRED)
find_package(SQLite3 3.31 REQUIRED)
if(APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBMTP REQUIRED IMPORTED_TARGET libmtp)
endif()
find_package(Qt6 6.11 REQUIRED COMPONENTS Quick QuickControls2 Network Concurrent LinguistTools HttpServer Svg)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Qt6 6.11 REQUIRED COMPONENTS DBus)
endif()
qt_standard_project_setup(REQUIRES 6.11)

qt_add_executable(oxygen
    src/main.cpp
    src/app/application.cpp src/app/application.h
    src/app/deviceentry.cpp src/app/deviceentry.h
    src/app/selectionmodel.cpp src/app/selectionmodel.h
    src/operations/bootstrapplan.cpp src/operations/bootstrapplan.h
    src/operations/operationcontroller.cpp src/operations/operationcontroller.h
    src/operations/devicejobs.cpp src/operations/devicejobs.h
    src/operations/payloadtransfer.cpp src/operations/payloadtransfer.h
    src/operations/fillerstorage.cpp src/operations/fillerstorage.h
    src/operations/operationstatus.h
    src/storage/filesystemaccess.cpp src/storage/filesystemaccess.h src/storage/storageaccess.h src/storage/storagepath.h
    src/app/preferences.cpp src/app/preferences.h
    src/development/commands.cpp
    src/development/simulateddevice.cpp src/development/simulateddevice.h
    src/devices/sshconnection.cpp src/devices/sshconnection.h
    src/devices/sshshell.cpp src/devices/sshshell.h src/devices/shellchannel.h
    src/devices/wifinetworks.cpp src/devices/wifinetworks.h
    src/terminal/shellsession.cpp src/terminal/shellsession.h
    src/terminal/terminalview.cpp src/terminal/terminalview.h
    src/support/httpserver.cpp src/support/httpserver.h
    src/devices/devicesession.cpp src/devices/devicesession.h
    src/catalog/unlockcatalog.cpp src/catalog/unlockcatalog.h
    src/catalog/appcatalog.cpp src/catalog/appcatalog.h
    src/catalog/appfeeds.cpp src/catalog/appfeeds.h
    src/catalog/opkgindex.cpp src/catalog/opkgindex.h
    src/catalog/catalogdata.cpp src/catalog/catalogdata.h
    src/catalog/catalogvalidation.cpp src/catalog/recipe.h
    src/catalog/bundlecatalog.cpp src/catalog/bundlecatalog.h
    src/devices/kindledetector.cpp src/devices/kindledetector.h
    src/devices/kindleusb.cpp src/devices/kindleusb.h
    src/storage/browserstate.cpp src/storage/browserstate.h
    src/gold/agentclient.cpp src/gold/agentclient.h src/gold/agentstatus.h
    src/gold/goldcommands.cpp src/gold/goldfiles.h
    src/gold/artifactservice.cpp src/gold/artifactservice.h
    src/gold/goldpairing.cpp
    src/gold/goldconfiguration.cpp src/gold/goldconfiguration.h
    src/gold/offlinebundle.cpp src/gold/offlinebundle.h
    src/gold/bundledownload.cpp src/gold/bundledownload.h
    src/gold/koreaderdownload.cpp src/gold/koreaderdownload.h
    src/gold/downloadreply.h
    src/gold/packagemirror.cpp src/gold/packagemirror.h
    src/support/diagnosticlog.cpp src/support/diagnosticlog.h
    src/devices/deviceejector.cpp src/devices/deviceejector.h
    src/devices/devicemounter.cpp src/devices/devicemounter.h src/devices/udisks.h
    src/storage/mtpstorage.cpp src/storage/mtpstorage.h
    src/development/simulator.cpp src/development/simulator.h
    translations/recipe_strings.h
)
target_include_directories(oxygen PRIVATE
    src src/app src/catalog src/devices src/storage src/gold src/support src/terminal
    ${VTERM_INCLUDE_DIR}
)
set(OXYGEN_BUNDLE_URL "" CACHE STRING "Base URL for the static unlock ZIP server")
target_compile_definitions(oxygen PRIVATE OXYGEN_DEFAULT_BUNDLE_URL="${OXYGEN_BUNDLE_URL}" OXYGEN_VERSION="${OXYGEN_VERSION}")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(oxygen PRIVATE src/storage/gvfsmtp.cpp src/storage/gvfsmtp.h)
endif()

# Apply project warnings to Oxygen sources before Qt adds generated code.
get_target_property(oxygen_sources oxygen SOURCES)
option(OXYGEN_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    set_property(SOURCE ${oxygen_sources} APPEND PROPERTY COMPILE_OPTIONS
        -Wall -Wextra -Wpedantic -Wformat=2 -Wshadow
        -Wnon-virtual-dtor -Woverloaded-virtual -Wimplicit-fallthrough
        $<$<BOOL:${OXYGEN_WARNINGS_AS_ERRORS}>:-Werror>
    )
elseif(MSVC)
    set_property(SOURCE ${oxygen_sources} APPEND PROPERTY COMPILE_OPTIONS /W4
        $<$<BOOL:${OXYGEN_WARNINGS_AS_ERRORS}>:/WX>)
endif()

# Quality tools are opt-in and do not add dependencies to normal app builds.
foreach(action IN ITEMS format format-check lint)
    add_custom_target(${action}
        COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/scripts/quality" ${action}
                --build-dir "${CMAKE_BINARY_DIR}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        USES_TERMINAL VERBATIM
    )
endforeach()
add_dependencies(lint oxygen)
add_custom_target(quality)
add_dependencies(quality format-check lint all_qmllint)
# The Oxygen QML module and the oxygen executable can share a case-insensitive build volume.
set(QT_QML_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/qml")
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(oxygen
    URI Oxygen
    VERSION 1.0
    QML_FILES
        qml/Main.qml qml/Sidebar.qml qml/Theme.qml qml/ActionButton.qml qml/ControlBackground.qml
        qml/DropdownMenu.qml qml/DropdownItem.qml qml/MenuSurface.qml
        qml/ActivityIndicator.qml qml/CheckRow.qml qml/ConfirmDialog.qml qml/LanguagePage.qml
        qml/HomePage.qml qml/AppIcon.qml qml/FillerPage.qml qml/DeveloperPanel.qml
        qml/AppArtwork.qml qml/AppBrowser.qml qml/Sizes.js
        qml/AppRow.qml qml/AppTile.qml qml/FeaturedApp.qml qml/BrowseCategories.qml qml/AppsDevicePanel.qml qml/AppDetails.qml
        qml/SettingsPage.qml qml/ShellPage.qml qml/WifiPage.qml qml/TransferProgress.qml
        qml/SurfacePage.qml qml/FormPicker.qml qml/DevicePicker.qml qml/Kindle4FirmwarePicker.qml qml/MtpFirmwareEditor.qml qml/WizardPage.qml
        qml/CreditsPage.qml qml/LogsPage.qml qml/DevicePage.qml qml/DevicesPage.qml qml/DeviceFacts.qml qml/KindleIcon.qml
    RESOURCES
        assets/fonts/Inter-Regular.ttf
        assets/fonts/Inter-Medium.ttf
        assets/fonts/Inter-SemiBold.ttf
        assets/fonts/LICENSE.txt
)
target_link_libraries(oxygen PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Network Qt6::Concurrent Qt6::HttpServer Qt6::Svg ssh LibArchive::LibArchive SQLite::SQLite3 ${VTERM_LIBRARY})
if(APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(oxygen PRIVATE PkgConfig::LIBMTP)
    target_compile_definitions(oxygen PRIVATE OXYGEN_HAS_LIBMTP=1)
endif()
if(APPLE)
    # libmtp.pc also lists the IOKit linker flag in its compiler options.
    get_target_property(mtp_options PkgConfig::LIBMTP INTERFACE_COMPILE_OPTIONS)
    if(mtp_options)
        list(REMOVE_ITEM mtp_options -framework IOKit)
        set_property(TARGET PkgConfig::LIBMTP PROPERTY INTERFACE_COMPILE_OPTIONS "${mtp_options}")
    endif()
    target_link_libraries(oxygen PRIVATE "-framework IOKit" "-framework CoreFoundation" "-framework DiskArbitration")
    set(OXYGEN_MACOS_DEV_SIGN_IDENTITY "-" CACHE STRING "Signing identity for the Debug app (use - for ad hoc)")
    set(oxygen_bundle_id org.katadelos.oxygen)
    set(oxygen_bundle_name Oxygen)
    set(oxygen_debug_id "${oxygen_bundle_id}.dev")
    set(oxygen_debug_name "Oxygen Development")
    string(TOLOWER "${CMAKE_BUILD_TYPE}" oxygen_build_type)
    if(XCODE)
        # Xcode expands its per-configuration settings when it processes the plist.
        set_target_properties(oxygen PROPERTIES
            XCODE_ATTRIBUTE_OXYGEN_BUNDLE_ID "$<IF:$<CONFIG:Debug>,${oxygen_debug_id},${oxygen_bundle_id}>"
            XCODE_ATTRIBUTE_OXYGEN_BUNDLE_NAME "$<IF:$<CONFIG:Debug>,${oxygen_debug_name},${oxygen_bundle_name}>"
            "XCODE_ATTRIBUTE_CODE_SIGN_STYLE[variant=Debug]" Manual
            "XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY[variant=Debug]" "${OXYGEN_MACOS_DEV_SIGN_IDENTITY}"
        )
        set(oxygen_bundle_id "$(OXYGEN_BUNDLE_ID)")
        set(oxygen_bundle_name "$(OXYGEN_BUNDLE_NAME)")
    elseif(NOT CMAKE_CONFIGURATION_TYPES AND oxygen_build_type STREQUAL "debug")
        set(oxygen_bundle_id "${oxygen_debug_id}")
        set(oxygen_bundle_name "${oxygen_debug_name}")
    endif()
    set_target_properties(oxygen PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in"
        OUTPUT_NAME Oxygen
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_BINARY_DIR}"
        MACOSX_BUNDLE_BUNDLE_NAME "${oxygen_bundle_name}"
        MACOSX_BUNDLE_GUI_IDENTIFIER "${oxygen_bundle_id}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_ICON_FILE oxygen.icns
    )
    set_source_files_properties(packaging/macos/oxygen.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(oxygen PRIVATE packaging/macos/oxygen.icns)
    if(NOT XCODE)
        set(oxygen_plist "$<TARGET_BUNDLE_CONTENT_DIR:oxygen>/Info.plist")
        if(CMAKE_CONFIGURATION_TYPES)
            # Ninja Multi-Config receives the same CMake-generated plist in each bundle.
            add_custom_command(TARGET oxygen POST_BUILD
                COMMAND "$<$<CONFIG:Debug>:/usr/bin/plutil;-replace;CFBundleIdentifier;-string;${oxygen_debug_id};${oxygen_plist}>"
                COMMAND "$<$<CONFIG:Debug>:/usr/bin/plutil;-replace;CFBundleName;-string;${oxygen_debug_name};${oxygen_plist}>"
                COMMAND "$<$<CONFIG:Debug>:/usr/bin/plutil;-replace;CFBundleDisplayName;-string;${oxygen_debug_name};${oxygen_plist}>"
                COMMAND_EXPAND_LISTS VERBATIM)
        endif()
        set_property(TARGET oxygen APPEND PROPERTY LINK_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in"
            "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/oxygen.icns")
        add_custom_command(TARGET oxygen POST_BUILD
            COMMAND "$<$<CONFIG:Debug>:/usr/bin/codesign;--force;--sign;${OXYGEN_MACOS_DEV_SIGN_IDENTITY};--timestamp=none;$<TARGET_BUNDLE_DIR:oxygen>>"
            COMMAND_EXPAND_LISTS VERBATIM)
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(oxygen PRIVATE Qt6::DBus)
endif()
qt_add_resources(oxygen desktop_icon PREFIX "/" FILES packaging/linux/oxygen.svg)
file(GLOB store_artwork CONFIGURE_DEPENDS
    data/store/images/*.svg data/store/images/*.png data/store/images/*.jpg)
file(GLOB store_artwork_notices CONFIGURE_DEPENDS
    data/store/images/*.LICENSE.txt data/store/images/notices/*.txt)
qt_add_resources(oxygen app_store PREFIX "/store" BASE data/store FILES
    data/store/app-catalog.json ${store_artwork}
)
qt_add_resources(oxygen device_scripts PREFIX "/" FILES scripts/device/koreader.sh)
target_compile_definitions(oxygen PRIVATE OXYGEN_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
file(GLOB oxygen_translations CONFIGURE_DEPENDS translations/oxygen_*.ts)
qt_add_translations(oxygen
    TS_FILES ${oxygen_translations}
    RESOURCE_PREFIX /i18n
)
install(TARGETS oxygen BUNDLE DESTINATION . RUNTIME DESTINATION bin)

if(APPLE)
    set(OXYGEN_DATA_DESTINATION Oxygen.app/Contents/Resources)
    set_source_files_properties(${store_artwork_notices} PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources/notices/app-icons")
    target_sources(oxygen PRIVATE ${store_artwork_notices})
else()
    set(OXYGEN_DATA_DESTINATION share/oxygen)
    install(FILES ${store_artwork_notices} DESTINATION "${OXYGEN_DATA_DESTINATION}/notices/app-icons")
endif()

install(FILES assets/fonts/LICENSE.txt DESTINATION "${OXYGEN_DATA_DESTINATION}/fonts")
install(FILES assets/notices/k2/LICENSE assets/notices/k2/UPSTREAM.md DESTINATION "${OXYGEN_DATA_DESTINATION}/notices/k2")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    configure_file(packaging/linux/oxygen.desktop.in generated/oxygen.desktop @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/generated/oxygen.desktop" DESTINATION share/applications)
    install(FILES packaging/linux/oxygen.svg DESTINATION share/icons/hicolor/scalable/apps)
endif()
