cmake_minimum_required(VERSION 3.16)
project(IndustrialVision VERSION 0.1.5 LANGUAGES CXX)

configure_file(README.md README.md COPYONLY)

include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network Concurrent)
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs videoio)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBCAMERA REQUIRED IMPORTED_TARGET libcamera)
find_path(SQLITE3_INCLUDE_DIR sqlite3.h)
find_library(SQLITE3_LIBRARY sqlite3)

if(NOT SQLITE3_INCLUDE_DIR OR NOT SQLITE3_LIBRARY)
    message(FATAL_ERROR "SQLite3 development files are required for IndustrialVision")
endif()

add_library(industrialvision INTERFACE)
target_include_directories(industrialvision INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${SQLITE3_INCLUDE_DIR}
    ${OpenCV_INCLUDE_DIRS}
)
target_link_libraries(industrialvision INTERFACE ${SQLITE3_LIBRARY} Qt6::Widgets Qt6::Network ${OpenCV_LIBS})

add_library(industrialvision_camera
    src/camera_manager.cpp
    include/industrialvision/camera/camera_manager.hpp
)
target_include_directories(industrialvision_camera PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(industrialvision_camera
    PUBLIC Qt6::Gui PkgConfig::LIBCAMERA ${OpenCV_LIBS}
)
target_include_directories(industrialvision_camera PUBLIC ${OpenCV_INCLUDE_DIRS})
target_compile_features(industrialvision_camera PRIVATE cxx_std_20)
set_source_files_properties(src/camera_manager.cpp PROPERTIES COMPILE_DEFINITIONS QT_NO_KEYWORDS)

add_library(industrialvision_ui_support STATIC
    src/login_dialog.cpp
    src/i18n.cpp
    src/i18n_es.cpp
    include/industrialvision/ui/login_dialog.hpp
    include/industrialvision/ui/i18n.hpp
)
target_include_directories(industrialvision_ui_support PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(industrialvision_ui_support PUBLIC industrialvision Qt6::Widgets Qt6::Network)

add_library(industrialvision_teaching STATIC
    src/teaching/roi_geometry.cpp
    src/teaching/template_recognizer.cpp
    src/teaching/object_recognizer.cpp
    src/teaching/state_recognizer.cpp
    src/inspection/recipe_evaluator.cpp
    src/teaching/object_reference.cpp
    src/teaching/reference_store.cpp
    src/teaching/image_selection_canvas.cpp
    src/teaching/teaching_page.cpp
    include/industrialvision/ui/image_selection_canvas.hpp
    include/industrialvision/ui/teaching_page.hpp
)
target_include_directories(industrialvision_teaching PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${OpenCV_INCLUDE_DIRS}
)
target_link_libraries(industrialvision_teaching PUBLIC Qt6::Widgets Qt6::Concurrent ${OpenCV_LIBS} industrialvision_ui_support)

add_executable(industrialvision_app
    src/main.cpp
    src/main_window.cpp
    include/industrialvision/ui/main_window.hpp
)
target_include_directories(industrialvision_app PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(industrialvision_app PRIVATE industrialvision industrialvision_camera industrialvision_teaching)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_subdirectory(packaging)
endif()

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)

    add_executable(industrialvision_tests tests/industrialvision_tests.cpp)
    target_link_libraries(industrialvision_tests PRIVATE industrialvision industrialvision_camera)
    add_test(NAME industrialvision_tests COMMAND industrialvision_tests)

    add_executable(industrialvision_ui_tests
        tests/industrialvision_ui_tests.cpp
        src/main_window.cpp
        include/industrialvision/ui/main_window.hpp
    )
    target_link_libraries(industrialvision_ui_tests PRIVATE industrialvision industrialvision_camera industrialvision_teaching Qt6::Test)
    add_test(NAME industrialvision_ui_tests COMMAND industrialvision_ui_tests)
    set_tests_properties(industrialvision_ui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(industrialvision_teaching_tests tests/teaching_tests.cpp)
    target_link_libraries(industrialvision_teaching_tests PRIVATE industrialvision_teaching Qt6::Test)
    add_test(NAME industrialvision_teaching_tests COMMAND industrialvision_teaching_tests)
    set_tests_properties(industrialvision_teaching_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(industrialvision_teaching_ui_tests tests/teaching_ui_tests.cpp)
    target_link_libraries(industrialvision_teaching_ui_tests PRIVATE industrialvision_teaching Qt6::Test)
    add_test(NAME industrialvision_teaching_ui_tests COMMAND industrialvision_teaching_ui_tests)
    set_tests_properties(industrialvision_teaching_ui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(industrialvision_camera_tests
        tests/camera_manager_tests.cpp
    )
    target_link_libraries(industrialvision_camera_tests PRIVATE industrialvision_camera Qt6::Test)
    add_test(NAME industrialvision_camera_tests COMMAND industrialvision_camera_tests)
    set_tests_properties(industrialvision_camera_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        LABELS "camera;hardware-optional"
    )
endif()
