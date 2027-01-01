# SPDX-License-Identifier: GPL-3.0-or-later
# Easy on the Eyes, graphics library. Included by build_linux.py after the
# engine's own graphics project(). The engine's files stay as they are: edited
# copies are made in the build folder, and every edit must find its exact place.
function(eote_edit variable before after)
  string(FIND "${${variable}}" "${before}" at)
  string(FIND "${${variable}}" "${before}" last REVERSE)
  if(at EQUAL -1 OR NOT at EQUAL last)
    message(FATAL_ERROR "Easy on the Eyes: this place has changed in the engine: ${before}")
  endif()
  string(REPLACE "${before}" "${after}" text "${${variable}}")
  set(${variable} "${text}" PARENT_SCOPE)
endfunction()
function(eote_swap name text)
  set(copy "${CMAKE_BINARY_DIR}/eyes/${name}")
  file(CONFIGURE OUTPUT "${copy}" CONTENT "${text}" @ONLY)
  foreach(target IN ITEMS aurora_core aurora_gx gcnllr-native-gx)
    get_target_property(sources ${target} SOURCES)
    set(found OFF)
    set(list)
    foreach(source IN LISTS sources)
      if("${source}" STREQUAL "${EOTE_ORIGINAL}")
        list(APPEND list "${copy}")
        set(found ON)
      else()
        list(APPEND list "${source}")
      endif()
    endforeach()
    if(found)
      set_property(TARGET ${target} PROPERTY SOURCES "${list}")
      get_filename_component(folder "${EOTE_ORIGINAL}" DIRECTORY)
      # Headers are found as if the copy still lay beside its original.
      get_property(extra SOURCE "${EOTE_ORIGINAL}" TARGET_DIRECTORY ${target} PROPERTY INCLUDE_DIRECTORIES)
      get_property(defines SOURCE "${EOTE_ORIGINAL}" TARGET_DIRECTORY ${target} PROPERTY COMPILE_DEFINITIONS)
      set(include "${folder}" ${extra} "${EOTE_EYES}")
      set_source_files_properties("${copy}" TARGET_DIRECTORY ${target} PROPERTIES INCLUDE_DIRECTORIES "${include}")
      if(defines)
        set_source_files_properties("${copy}" TARGET_DIRECTORY ${target} PROPERTIES COMPILE_DEFINITIONS "${defines}")
      endif()
      message(STATUS "Easy on the Eyes: ${name} in ${target}")
      return()
    endif()
  endforeach()
  message(FATAL_ERROR "Easy on the Eyes: no target uses ${EOTE_ORIGINAL}")
endfunction()
macro(eote_read path)
  set(EOTE_ORIGINAL "${path}")
  file(READ "${path}" EOTE_TEXT)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
endmacro()
function(eote_apply)
  set(EOTE_EYES "${EOTE_ROOT}/eyes")
  set(native "${WIILLR_CORE_SOURCE_DIR}/native/gx")
  set(adapted "${CMAKE_BINARY_DIR}/gcnllr-services/adapted")

  # Show a finished step several times, each time with its own picture.
  eote_read("${adapted}/common.cpp")
  eote_edit(EOTE_TEXT "static void run_deferred_present();\nstatic void deferred_present_tick();"
    "bool (*g_eotePresent)(wgpu::CommandEncoder&, const EndFrameCallback&) = nullptr;\nvoid (*g_eoteTick)() = nullptr;\nstatic void run_deferred_present();\nstatic void deferred_present_tick();")
  eote_edit(EOTE_TEXT "      callback(encoder);\n      if (presents && scanout)"
    "      if (!presents || !g_eotePresent || !g_eotePresent(encoder, callback))\n        callback(encoder);\n      if (presents && scanout)")
  # The pictures after the first go out between the worker's other jobs.
  eote_edit(EOTE_TEXT "static void deferred_present_tick() {\n" "static void deferred_present_tick() {\n  if (g_eoteTick)\n    g_eoteTick();\n")
  eote_swap(common.cpp "${EOTE_TEXT}")

  # Plain VSync: never a torn picture, every picture waits for its refresh.
  eote_read("${adapted}/gpu.cpp")
  eote_edit(EOTE_TEXT "if (supports(wgpu::PresentMode::FifoRelaxed)) {" "if (false) {")
  eote_swap(gpu.cpp "${EOTE_TEXT}")

  eote_read("${native}/gx.cpp")
  eote_edit(EOTE_TEXT "settings.vsync=false;settings.startFullscreen=false;" "settings.vsync=eote::enabled();settings.startFullscreen=false;settings.allowCpuAdapter=std::getenv(\"EOTE_TEST_CPU\")!=nullptr;")
  eote_edit(EOTE_TEXT "#include \"gpu_bridge.hpp\"" "#include \"gpu_bridge.hpp\"\n#include \"glide.hpp\"")
  eote_swap(gx.cpp "${EOTE_TEXT}")

  eote_read("${native}/gpu_bridge.cpp")
  eote_edit(EOTE_TEXT "#include \"display_aspect.hpp\"" "#include \"display_aspect.hpp\"\n#include \"glide.hpp\"")
  eote_edit(EOTE_TEXT "    std::array<uint32_t,3> filter{};\n};\nstatic std::shared_ptr<PresentationFrame> pending_presentation;"
    "    std::array<uint32_t,3> filter{};\n    std::shared_ptr<const eote::Picture> eyes;\n};\nstatic std::shared_ptr<PresentationFrame> pending_presentation;\n}\nnamespace eote {void attach(std::shared_ptr<const Picture> p){if(gcnllr::gpu_bridge::pending_presentation)gcnllr::gpu_bridge::pending_presentation->eyes=std::move(p);}}\nnamespace gcnllr::gpu_bridge {")
  eote_edit(EOTE_TEXT "    worker::enqueue_work([display,aspect] {\n        display_aspect::active=aspect;gpu::set_present_source_override(display.get());"
    "    eote::submitted(aurora::window::get_sdl_window());\n    worker::enqueue_work([display,aspect,frame] {\n        eote::select(frame?frame->eyes:nullptr,display.get());\n        display_aspect::active=aspect;gpu::set_present_source_override(display.get());")
  eote_swap(gpu_bridge.cpp "${EOTE_TEXT}")

  target_sources(gcnllr-native-gx PRIVATE "${EOTE_EYES}/glide.cpp")
  target_include_directories(gcnllr-native-gx PRIVATE "${EOTE_EYES}" "${native}")
endfunction()
cmake_language(DEFER CALL eote_apply)
