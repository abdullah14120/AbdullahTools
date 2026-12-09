cmake_minimum_required(VERSION 3.16)
project(AbdullahTool VERSION 3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

if(MSVC)
    add_compile_options(/utf-8)
endif()

# تعريف QT_VERSION_MAJOR=6 المطلوب داخل ElaWidgetTools/CMakeLists.txt
find_package(QT NAMES Qt6 REQUIRED COMPONENTS Core Gui Widgets Network)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network)

# دمج مكتبة ElaWidgetTools V3.0 مباشرة بدون بناء الأمثلة
set(ELAWIDGETTOOLS_BUILD_STATIC_LIB OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/ElaWidgetTools/ElaWidgetTools)

# تصحيح نقص تضمين <QPoint> و <QIODevice> في ElaWidgetTools V3.0 مع Qt 6.6.2 / MSVC
target_precompile_headers(ElaWidgetTools PRIVATE <QPoint> <QIODevice>)

add_executable(AbdullahTool
    main.cpp
)

if(MSVC)
    set_target_properties(AbdullahTool PROPERTIES
        WIN32_EXECUTABLE TRUE
        LINK_FLAGS "/ENTRY:mainCRTStartup"
    )
endif()

target_link_libraries(AbdullahTool PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Ela::WidgetTools
    ws2_32
)
