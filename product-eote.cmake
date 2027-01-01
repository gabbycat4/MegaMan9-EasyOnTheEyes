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
