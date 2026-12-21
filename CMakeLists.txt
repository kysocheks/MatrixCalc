cmake_minimum_required(VERSION 3.16)
project(MatrixCalc LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8 /EHsc)
    list(APPEND CMAKE_PREFIX_PATH "${CMAKE_CURRENT_SOURCE_DIR}/obj/qt-sdk/5.15.2/msvc2019_64")
endif()

find_package(Qt5 5.12 REQUIRED COMPONENTS Widgets Concurrent)

add_executable(MatrixCalc WIN32
    src/main.cpp
    "src/main_control(1)/matrix_controller.cpp"
    "src/main_control(1)/progress.cpp"
    src/matrix_operations/matrix_operations.cpp
    "src/memory_control(4)/memory_control.cpp"
    src/ui/main_window.cpp
    src/ui/matrix_panel.cpp
    src/ui/matrix_input.cpp
    src/ui/matrix_view.cpp
    src/ui/matrix_model.cpp
    src/ui/tasks.cpp
    src/ui/theme.cpp
    src/ui/resources.qrc
)

target_include_directories(MatrixCalc PRIVATE src)
target_link_libraries(MatrixCalc PRIVATE Qt5::Widgets Qt5::Concurrent)
set_target_properties(MatrixCalc PROPERTIES AUTORCC ON)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT MatrixCalc)

if(WIN32 AND TARGET Qt5::QWindowsIntegrationPlugin)
    add_custom_command(TARGET MatrixCalc POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:Qt5::Core> $<TARGET_FILE:Qt5::Gui>
            $<TARGET_FILE:Qt5::Widgets> $<TARGET_FILE:Qt5::Concurrent>
            $<TARGET_FILE_DIR:MatrixCalc>
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:MatrixCalc>/platforms"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:Qt5::QWindowsIntegrationPlugin>
            "$<TARGET_FILE_DIR:MatrixCalc>/platforms"
        VERBATIM)
endif()
