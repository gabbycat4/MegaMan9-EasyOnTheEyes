# SPDX-License-Identifier: GPL-3.0-or-later
# Mega Man 9 alone (Easy on the Eyes, Linux). The author's product.cmake also
# composes the original Wii Menu, which needs a second original program. Its
# providers are build options: choose none, then keep only our own code catalog.
set(WIILLR_MENU_PICTURES none CACHE STRING "No Wii Menu pictures")
set(WIILLR_MENU_TEXT none CACHE STRING "No Wii Menu text")
set(WIILLR_MENU_FRAME none CACHE STRING "No Wii Menu frame")
set(WIILLR_MENU_TRANSFORM OFF CACHE BOOL "No Wii Menu transforms")
include("${CMAKE_CURRENT_LIST_DIR}/product.cmake")
set(WIILLR_PRODUCT_CATALOG "${WIILLR_MM9_ROOT}/catalog.cmake")
# The sound donor's capture logger names three functions of PcapFile.cpp, which
# the engine does not list. Newer compilers (gcc 16) keep those names, and the
# program then fails to link. Add the donor's own file once its target exists.
cmake_language(DEFER CALL target_sources bluewake_dsp_donor PRIVATE
  "${WIILLR_DSP_DONOR_SOURCE}/Source/Core/Common/PcapFile.cpp")
# Easy on the Eyes: the screen gives the time (eyes/pacing.cpp wraps the
# engine's timer), and every picture is fetched at the right moment (eyes/gx.c).
# The save states (eyes/state.cpp) need to look into three private parts more.
function(eote_wrap _target _folder _file)
  get_target_property(_sources ${_target} SOURCES)
  list(FIND _sources ${_folder}/${_file} _at)
  if(_at EQUAL -1)
    message(FATAL_ERROR "Easy on the Eyes: the engine's ${_file} has moved")
  endif()
  string(REPLACE "Transport.cpp" "bluetooth.cpp" _ours "${_file}")
  list(REMOVE_ITEM _sources ${_folder}/${_file})
  list(APPEND _sources "${WIILLR_MM9_ROOT}/eyes/${_ours}")
  get_source_file_property(_defines ${_folder}/${_file} COMPILE_DEFINITIONS)
  if(_defines)
    set_property(SOURCE "${WIILLR_MM9_ROOT}/eyes/${_ours}" PROPERTY COMPILE_DEFINITIONS "${_defines}")
  endif()
  set_property(TARGET ${_target} PROPERTY SOURCES "${_sources}")
endfunction()
function(eote_game_side)
  foreach(_file IN ITEMS pacing.cpp gx.c ios.c)
    eote_wrap(wii_boot src ${_file})
  endforeach()
  eote_wrap(wii_fs src fs.cpp)
  target_include_directories(wii_fs PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/src")
  eote_wrap(wii_bluetooth third_party/dolphin-bluetooth Transport.cpp)
  target_sources(wii_boot PRIVATE "${WIILLR_MM9_ROOT}/eyes/state.cpp")
  target_include_directories(wii_boot PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/src")
endfunction()
cmake_language(DEFER CALL eote_game_side)
