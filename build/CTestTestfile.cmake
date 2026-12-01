# CMake generated Testfile for 
# Source directory: /home/demo/Desktop/OpenVisionInspector
# Build directory: /home/demo/Desktop/OpenVisionInspector/build
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(industrialvision_tests "/home/demo/Desktop/OpenVisionInspector/build/industrialvision_tests")
set_tests_properties(industrialvision_tests PROPERTIES  _BACKTRACE_TRIPLES "/home/demo/Desktop/OpenVisionInspector/CMakeLists.txt;96;add_test;/home/demo/Desktop/OpenVisionInspector/CMakeLists.txt;0;")
add_test(industrialvision_ui_tests "/home/demo/Desktop/OpenVisionInspector/build/industrialvision_ui_tests")
set_tests_properties(industrialvision_ui_tests PROPERTIES  ENVIRONMENT "QT_QPA_PLATFORM=offscreen" _BACKTRACE_TRIPLES "/home/demo/Desktop/OpenVisionInspector/CMakeLists.txt;104;add_test;/home/demo/Desktop/OpenVisionInspector/CMakeLists.txt;0;")
add_test(industrialvision_teaching_tests "/home/demo/Desktop/OpenVisionInspector/build/industrialvision_teaching_tests")
set_tests_properties(industrialvision_teaching_tests PROPERTIES  ENVIRONMENT "QT_QPA_PLATFORM=offscreen" _BACKTRACE_TRIPLES "/home/demo/Desktop/OpenVisionInspector/CMakeLists.txt;109;add_test;/home/demo/Desktop/OpenVisionInspector/CMakeLists.txt;0;")
add_test(industrialvision_teaching_ui_tests "/home/demo/Desktop/OpenVisionInspector/build/industrialvision_teaching_ui_tests")
set_tests_properties(industrialvision_teaching_ui_tests PROPERTIES  ENVIRONMENT "QT_QPA_PLATFORM=offscreen" _BACKTRACE_TRIPLES "/home/demo/Desktop/OpenVisionInspector/CMakeLists.txt;114;add_test;/home/demo/Desktop/OpenVisionInspector/CMakeLists.txt;0;")
add_test(industrialvision_camera_tests "/home/demo/Desktop/OpenVisionInspector/build/industrialvision_camera_tests")
set_tests_properties(industrialvision_camera_tests PROPERTIES  ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS "camera;hardware-optional" _BACKTRACE_TRIPLES "/home/demo/Desktop/OpenVisionInspector/CMakeLists.txt;121;add_test;/home/demo/Desktop/OpenVisionInspector/CMakeLists.txt;0;")
subdirs("packaging")
