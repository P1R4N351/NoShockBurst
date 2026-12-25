# NoShockBurst: modemless wideband 2.4 GHz nRF24L01+ ESB / Logitech Unifying / ANT+ receiver on bare ESP32-S3.
# Strictly receive-only: no transmit code linked (verified post-build by no_tx.cmake).
cmake_minimum_required(VERSION 3.22)

set(ENV{IDF_COMPONENT_MANAGER} 0)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/components")
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)

get_filename_component(repo "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
file(TO_CMAKE_PATH "$ENV{HOME}" home_dir)
file(TO_CMAKE_PATH "$ENV{IDF_PATH}" idf_dir)
foreach(map "${home_dir}=~" "${idf_dir}=/IDF" "${repo}=.")
  if(NOT map MATCHES "^=")
    idf_build_set_property(COMPILE_OPTIONS "-ffile-prefix-map=${map}" APPEND)
  endif()
endforeach()

project(noshockburst)

add_custom_command(TARGET ${CMAKE_PROJECT_NAME}.elf POST_BUILD
  COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DELF=$<TARGET_FILE:${CMAKE_PROJECT_NAME}.elf>
          -P ${CMAKE_CURRENT_LIST_DIR}/no_tx.cmake)
