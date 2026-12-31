 target_compile_definitions(gpui PUBLIC GPUI_HAS_WINDOWS=1)
 find_program(FXC fxc REQUIRED)
 set(flat_header "${CMAKE_CURRENT_BINARY_DIR}/flat_ps.h")
 add_custom_command(OUTPUT "${flat_header}"
  COMMAND "${FXC}" /nologo /WX /O3 /T ps_4_0 /E flat_quad /Fh "${flat_header}"
   /Vn flat_ps /I "${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/d3d11" "${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/d3d11/flat.hlsl"
  DEPENDS src/renderer/d3d11/quad.hlsl src/renderer/d3d11/flat.hlsl VERBATIM)
 target_sources(gpui PRIVATE "${flat_header}")
 foreach(shader quad batch)
  foreach(stage vs ps)
   set(header "${CMAKE_CURRENT_BINARY_DIR}/${shader}_${stage}.h")
   add_custom_command(OUTPUT "${header}"
    COMMAND "${FXC}" /nologo /WX /O3 /T ${stage}_4_0 /E ${stage} /Fh "${header}" /Vn ${shader}_${stage} "${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/d3d11/${shader}.hlsl"
    DEPENDS src/renderer/d3d11/${shader}.hlsl VERBATIM)
   target_sources(gpui PRIVATE "${header}")
  endforeach()
 endforeach()
 target_include_directories(gpui PRIVATE src/platform/windows "${CMAKE_CURRENT_BINARY_DIR}")
 target_sources(gpui PRIVATE src/renderer/d3d11/session.cpp src/platform/windows/directwrite.cpp
  src/platform/windows/host.cpp src/platform/windows/backend.cpp
  src/platform/windows/images.cpp src/platform/windows/desktop.cpp src/platform/windows/fonts.cpp)
 target_link_libraries(gpui PRIVATE crypt32 cabinet bcrypt winmm winhttp dwmapi propsys advapi32 uuid)
 target_link_libraries(gpui PRIVATE windowscodecs xmllite shlwapi comctl32 imm32 shell32 comdlg32 wtsapi32)
 target_link_libraries(gpui PRIVATE d3d11 dxgi d2d1 dwrite user32 gdi32 ole32 oleaut32 uiautomationcore)
