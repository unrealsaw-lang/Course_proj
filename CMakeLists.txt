cmake_minimum_required(VERSION 3.16)

project(PublishingSystem VERSION 0.1 LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Sql PrintSupport)
find_package(Qt6 COMPONENTS GuiPrivate QUIET)

include(FetchContent)

set(ZLIB_BUILD_TESTING OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    zlib
    GIT_REPOSITORY https://github.com/madler/zlib.git
    GIT_TAG v1.3.1
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(zlib)

set(ZLIB_INCLUDE_DIR "${zlib_SOURCE_DIR};${zlib_BINARY_DIR}" CACHE PATH "" FORCE)
if(TARGET zlibstatic)
    set(ZLIB_LIBRARY zlibstatic CACHE STRING "" FORCE)
    if(NOT TARGET ZLIB::ZLIB)
        add_library(ZLIB::ZLIB ALIAS zlibstatic)
    endif()
elseif(TARGET zlib)
    set(ZLIB_LIBRARY zlib CACHE STRING "" FORCE)
    if(NOT TARGET ZLIB::ZLIB)
        add_library(ZLIB::ZLIB ALIAS zlib)
    endif()
endif()

set(QUAZIP_QT_MAJOR_VERSION 6 CACHE STRING "" FORCE)
set(QUAZIP_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(CMAKE_SKIP_INSTALL_ALL_DEPENDENCY ON)
set(_SAVED_SKIP_INSTALL_RULES ${CMAKE_SKIP_INSTALL_RULES})
set(CMAKE_SKIP_INSTALL_RULES ON)
FetchContent_Declare(
    quazip
    GIT_REPOSITORY https://github.com/stachenov/quazip.git
    GIT_TAG v1.4
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(quazip)
set(CMAKE_SKIP_INSTALL_RULES ${_SAVED_SKIP_INSTALL_RULES})

find_package(OpenMP COMPONENTS CXX QUIET)

if(WIN32 AND NOT DEFINED MSYS2_PREFIX)
    set(MSYS2_PREFIX "D:/msys2/ucrt64")
endif()

if(DEFINED MSYS2_PREFIX AND EXISTS "${MSYS2_PREFIX}")
    set(ENV{PKG_CONFIG_PATH} "${MSYS2_PREFIX}/lib/pkgconfig;$ENV{PKG_CONFIG_PATH}")
    list(PREPEND CMAKE_PREFIX_PATH "${MSYS2_PREFIX}")
endif()

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(POPPLER_QT6 IMPORTED_TARGET poppler-qt6)
    pkg_check_modules(POPPLER_CPP IMPORTED_TARGET poppler-cpp)
    pkg_check_modules(TESSERACT IMPORTED_TARGET tesseract)
    pkg_check_modules(CURL IMPORTED_TARGET libcurl)
endif()

find_package(CURL QUIET)
if(NOT TARGET CURL::libcurl_shared)
    if(TARGET CURL::libcurl)
        add_library(CURL::libcurl_shared ALIAS CURL::libcurl)
    elseif(TARGET PkgConfig::CURL)
        add_library(CURL::libcurl_shared INTERFACE)
        target_link_libraries(CURL::libcurl_shared INTERFACE PkgConfig::CURL)
    endif()
endif()

find_package(Tesseract QUIET)
if(NOT TARGET Tesseract::libtesseract)
    if(TARGET PkgConfig::TESSERACT)
        add_library(Tesseract::libtesseract INTERFACE)
        target_link_libraries(Tesseract::libtesseract INTERFACE PkgConfig::TESSERACT)
    else()
        set(_tesseract_inc_hints /usr/include /usr/local/include)
        set(_tesseract_lib_hints /usr/lib /usr/local/lib)
        if(DEFINED MSYS2_PREFIX AND NOT "${MSYS2_PREFIX}" STREQUAL "")
            list(PREPEND _tesseract_inc_hints "${MSYS2_PREFIX}/include")
            list(PREPEND _tesseract_lib_hints "${MSYS2_PREFIX}/lib")
        endif()

        find_path(TESSERACT_INCLUDE_DIR
            NAMES tesseract/baseapi.h
            HINTS ${_tesseract_inc_hints}
        )
        find_library(TESSERACT_LIBRARY
            NAMES tesseract libtesseract
            HINTS ${_tesseract_lib_hints}
        )
        if(TESSERACT_INCLUDE_DIR AND TESSERACT_LIBRARY)
            add_library(Tesseract::libtesseract UNKNOWN IMPORTED)
            set_target_properties(Tesseract::libtesseract PROPERTIES
                IMPORTED_LOCATION "${TESSERACT_LIBRARY}"
                INTERFACE_INCLUDE_DIRECTORIES "${TESSERACT_INCLUDE_DIR}"
            )
        else()
            message(FATAL_ERROR
                "Tesseract not found. On Windows (MSYS2), install mingw-w64-ucrt-x86_64-tesseract-ocr "
                "(or set -DMSYS2_PREFIX=...). On Ubuntu/Debian, install libtesseract-dev and libleptonica-dev."
            )
        endif()
    endif()
endif()

if(TARGET OpenMP::OpenMP_CXX AND TARGET Tesseract::libtesseract)
    target_link_libraries(Tesseract::libtesseract INTERFACE OpenMP::OpenMP_CXX)
endif()

set(PROJECT_SOURCES
    Main/main.cpp
    Collection/Collection.h
    Catalog/Article.cpp
    Catalog/Article.h
    Catalog/Book.cpp
    Catalog/Book.h
    Catalog/CatalogService.cpp
    Catalog/CatalogService.h
    Catalog/CustomItem.cpp
    Catalog/CustomItem.h
    Catalog/Item.cpp
    Catalog/Item.h
    Catalog/Magazine.cpp
    Catalog/Magazine.h
    Exceptions/AuthException.h
    Exceptions/InvalidDataException.h
    Exceptions/NotFoundException.h
    Exceptions/OrderException.h
    Exceptions/PublishingSystemException.h
    Finance/Attachment.cpp
    Finance/Attachment.h
    Finance/AttachmentService.cpp
    Finance/AttachmentService.h
    Finance/Client.cpp
    Finance/Client.h
    Finance/Order.cpp
    Finance/Order.h
    Finance/OrderService.cpp
    Finance/OrderService.h
    Initializer/Initializer.cpp
    Initializer/Initializer.h
    Initializer/EbookImporter.cpp
    Initializer/EbookImporter.h
    People/Person.cpp
    People/Person.h
    Publishing/FileManager.cpp
    Publishing/FileManager.h
    Publishing/Publisher.cpp
    Publishing/Publisher.h
    Security/AuthorizationInfo.cpp
    Security/AuthorizationInfo.h
    Security/AuthService.cpp
    Security/AuthService.h
    Security/IdGenerator.cpp
    Security/IdGenerator.h
    Security/OrderStorage.cpp
    Security/OrderStorage.h
    Security/UserStorage.cpp
    Security/UserStorage.h
    Security/WorkStorage.cpp
    Security/WorkStorage.h
    Staff/Admin.cpp
    Staff/Admin.h
    Staff/Author.cpp
    Staff/Author.h
    Ui/UserPage.cpp
    Ui/UserPage.h
    Ui/UserPage.ui
    Ui/LoginPage.cpp
    Ui/LoginPage.h
    Ui/LoginPage.ui
    Ui/AdminPage.cpp
    Ui/AdminPage.h
    Ui/AdminPage.ui
    Ui/AuthorPage.cpp
    Ui/AuthorPage.h
    Ui/AuthorPage.ui
    Ui/UiService.cpp
    Ui/UiService.h
)

if(TARGET QuaZip::QuaZip)
    add_compile_definitions(HAVE_QUAZIP)
endif()

if(TARGET PkgConfig::POPPLER_QT6)
    add_compile_definitions(HAVE_POPPLER_QT6)
elseif(TARGET PkgConfig::POPPLER_CPP)
    add_compile_definitions(HAVE_POPPLER_CPP)
endif()

if(TARGET Tesseract::libtesseract)
    add_compile_definitions(HAVE_TESSERACT)
endif()

qt_add_executable(PublishingSystem
    MANUAL_FINALIZATION
    ${PROJECT_SOURCES}
)

target_compile_features(PublishingSystem PRIVATE cxx_std_23)

if(WIN32 AND TARGET QuaZip::QuaZip)
    add_custom_command(TARGET PublishingSystem POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:QuaZip::QuaZip>
            $<TARGET_FILE_DIR:PublishingSystem>
        COMMENT "Copying QuaZip runtime DLL next to PublishingSystem.exe"
    )
endif()

target_include_directories(PublishingSystem PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/Main
    ${CMAKE_CURRENT_SOURCE_DIR}/Collection
    ${CMAKE_CURRENT_SOURCE_DIR}/Catalog
    ${CMAKE_CURRENT_SOURCE_DIR}/Exceptions
    ${CMAKE_CURRENT_SOURCE_DIR}/Finance
    ${CMAKE_CURRENT_SOURCE_DIR}/Initializer
    ${CMAKE_CURRENT_SOURCE_DIR}/People
    ${CMAKE_CURRENT_SOURCE_DIR}/Publishing
    ${CMAKE_CURRENT_SOURCE_DIR}/Security
    ${CMAKE_CURRENT_SOURCE_DIR}/Staff
    ${CMAKE_CURRENT_SOURCE_DIR}/Ui
)

target_link_libraries(PublishingSystem PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Sql
    Qt6::PrintSupport
    QuaZip::QuaZip
    Tesseract::libtesseract
)

if(TARGET ZLIB::ZLIB)
    target_link_libraries(PublishingSystem PRIVATE ZLIB::ZLIB)
endif()

if(TARGET Qt6::GuiPrivate)
    target_link_libraries(PublishingSystem PRIVATE Qt6::GuiPrivate)
endif()

if(TARGET PkgConfig::POPPLER_QT6)
    target_link_libraries(PublishingSystem PRIVATE PkgConfig::POPPLER_QT6)
elseif(TARGET PkgConfig::POPPLER_CPP)
    target_link_libraries(PublishingSystem PRIVATE PkgConfig::POPPLER_CPP)
endif()

set_target_properties(PublishingSystem PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

include(GNUInstallDirs)
install(TARGETS PublishingSystem
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)