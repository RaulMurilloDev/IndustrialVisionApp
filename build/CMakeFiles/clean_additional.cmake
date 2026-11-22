# Additional clean files
cmake_minimum_required(VERSION 3.16)

if("${CONFIG}" STREQUAL "" OR "${CONFIG}" STREQUAL "Debug")
  file(REMOVE_RECURSE
  "CMakeFiles/industrialvision_app_autogen.dir/AutogenUsed.txt"
  "CMakeFiles/industrialvision_app_autogen.dir/ParseCache.txt"
  "CMakeFiles/industrialvision_camera_autogen.dir/AutogenUsed.txt"
  "CMakeFiles/industrialvision_camera_autogen.dir/ParseCache.txt"
  "CMakeFiles/industrialvision_camera_tests_autogen.dir/AutogenUsed.txt"
  "CMakeFiles/industrialvision_camera_tests_autogen.dir/ParseCache.txt"
  "CMakeFiles/industrialvision_teaching_autogen.dir/AutogenUsed.txt"
  "CMakeFiles/industrialvision_teaching_autogen.dir/ParseCache.txt"
  "CMakeFiles/industrialvision_teaching_tests_autogen.dir/AutogenUsed.txt"
  "CMakeFiles/industrialvision_teaching_tests_autogen.dir/ParseCache.txt"
  "CMakeFiles/industrialvision_teaching_ui_tests_autogen.dir/AutogenUsed.txt"
  "CMakeFiles/industrialvision_teaching_ui_tests_autogen.dir/ParseCache.txt"
  "CMakeFiles/industrialvision_tests_autogen.dir/AutogenUsed.txt"
  "CMakeFiles/industrialvision_tests_autogen.dir/ParseCache.txt"
  "CMakeFiles/industrialvision_ui_support_autogen.dir/AutogenUsed.txt"
  "CMakeFiles/industrialvision_ui_support_autogen.dir/ParseCache.txt"
  "CMakeFiles/industrialvision_ui_tests_autogen.dir/AutogenUsed.txt"
  "CMakeFiles/industrialvision_ui_tests_autogen.dir/ParseCache.txt"
  "industrialvision_app_autogen"
  "industrialvision_camera_autogen"
  "industrialvision_camera_tests_autogen"
  "industrialvision_teaching_autogen"
  "industrialvision_teaching_tests_autogen"
  "industrialvision_teaching_ui_tests_autogen"
  "industrialvision_tests_autogen"
  "industrialvision_ui_support_autogen"
  "industrialvision_ui_tests_autogen"
  )
endif()
