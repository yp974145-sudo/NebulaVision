cmake_minimum_required(VERSION 3.21)
project(NebulaVision LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Widgets Sql Network Concurrent Multimedia MultimediaWidgets HttpServer)

# 与原pro共同保留；源码目录限定为正式模块，避免把临时测试入口编进客户端。
file(GLOB CLIENT_SOURCES CONFIGURE_DEPENDS model/*.cpp util/*.cpp service/*.cpp view/*.cpp player/*.cpp)
file(GLOB CLIENT_HEADERS CONFIGURE_DEPENDS model/*.h util/*.h service/*.h view/*.h player/*.h)
add_executable(class15 main.cpp resources.qrc ${CLIENT_SOURCES} ${CLIENT_HEADERS})
target_include_directories(class15 PRIVATE util)
target_link_libraries(class15 PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Sql Qt6::Network Qt6::Concurrent Qt6::Multimedia Qt6::MultimediaWidgets)
if(WIN32)
    set_target_properties(class15 PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
add_executable(nebulavision_server
    backend/monitor/camerarepository.cpp
    backend/monitor/cameraservice.cpp
    backend/monitor/controller.cpp
    backend/monitor/controller.h
    backend/monitor/eventrepository.cpp
    backend/monitor/eventservice.cpp
    backend/monitor/monitor.h
    backend/monitor/pages.cpp
    backend/monitor/recordingrepository.cpp
    backend/monitor/recordingservice.cpp
    backend/auth/logincontroller.cpp backend/auth/logincontroller.h
    backend/auth/loginservice.cpp backend/auth/loginservice.h
    backend/auth/userrepository.cpp backend/auth/userrepository.h
    backend/main.cpp backend/apiserver.cpp backend/mediaadapter.cpp backend/recorder.cpp backend/redisclient.cpp backend/detectionjobs.cpp backend/apiserver.h
    backend/mediaadapter.h backend/recorder.h backend/recordingfailure.h backend/redisclient.h backend/detectionjobs.h backend/serverdb.h)
target_link_libraries(nebulavision_server PRIVATE Qt6::Core Qt6::Sql Qt6::Network Qt6::Concurrent Qt6::HttpServer)
if(WIN32)
    target_link_libraries(nebulavision_server PRIVATE ws2_32)
endif()
# 本机 MinGW 调试复用现有的 Qt 和 MySQL 驱动，独立命名以保留 qmake 演示程序。
if(WIN32 AND MINGW AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/bin-qt6/sqldrivers/qsqlmysql.dll")
    # 本机调试客户端也需要对应的 API 程序。发布包和其他平台不自动拉起服务。
    if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../x/runtime-python" OR DEFINED ENV{NEBULAVISION_RESOURCES_ROOT}))
        add_dependencies(class15 nebulavision_server)
        set_source_files_properties(main.cpp PROPERTIES COMPILE_DEFINITIONS NEBULA_LOCAL_DEBUG)
    endif()
    set_target_properties(class15 nebulavision_server PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/bin-qt6"
        DEBUG_POSTFIX "_cmake_debug")
endif()

install(TARGETS class15 nebulavision_server RUNTIME DESTINATION bin)
install(DIRECTORY agent DESTINATION . PATTERN "__pycache__" EXCLUDE)
install(DIRECTORY NebulaVision/docs DESTINATION NebulaVision)

# 可选的云端运行验收入口，默认不影响正常客户端构建。
option(NEBULAVISION_ACCEPTANCE "Build Linux GUI acceptance runner" OFF)
if(NEBULAVISION_ACCEPTANCE)
    add_executable(linux_gui_acceptance tests/linux_acceptance_gui.cpp tests/clip_recovery_check.cpp resources.qrc ${CLIENT_SOURCES} ${CLIENT_HEADERS})
    target_compile_definitions(linux_gui_acceptance PRIVATE NEBULAVISION_EMBED_RECOVERY)
    target_include_directories(linux_gui_acceptance PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} util)
    target_link_libraries(linux_gui_acceptance PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Sql Qt6::Network Qt6::Concurrent Qt6::Multimedia Qt6::MultimediaWidgets)
endif()

# 可选本机回归入口，默认不参与日常构建。
option(NEBULAVISION_LOCAL_CHECKS "Build local playback and recovery checks" OFF)
if(NEBULAVISION_LOCAL_CHECKS)
    foreach(check IN ITEMS stage8_check clip_recovery_check)
        add_executable(${check} tests/${check}.cpp resources.qrc ${CLIENT_SOURCES} ${CLIENT_HEADERS})
        target_include_directories(${check} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} util)
        target_link_libraries(${check} PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Sql Qt6::Network Qt6::Concurrent Qt6::Multimedia Qt6::MultimediaWidgets)
    endforeach()
    enable_testing()
    add_executable(stream_check tests/stream_check.cpp player/ffmpegplayer.cpp player/ffmpegplayer.h player/videoplayer.h)
    target_link_libraries(stream_check PRIVATE Qt6::Widgets)
    add_test(NAME stream_check COMMAND stream_check)
    set_tests_properties(stream_check PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    add_executable(recording_range_check tests/recording_range_check.cpp)
    target_include_directories(recording_range_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(recording_range_check PRIVATE Qt6::Core Qt6::Network Qt6::HttpServer)
    add_test(NAME recording_range_check COMMAND recording_range_check)
    add_executable(network_ai_check tests/network_ai_check.cpp backend/redisclient.cpp)
    target_include_directories(network_ai_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(network_ai_check PRIVATE Qt6::Core Qt6::Network)
    if(WIN32)
        target_link_libraries(network_ai_check PRIVATE ws2_32)
    endif()
    add_test(NAME network_ai_check COMMAND network_ai_check)
    set_tests_properties(network_ai_check PROPERTIES TIMEOUT 20)
endif()
