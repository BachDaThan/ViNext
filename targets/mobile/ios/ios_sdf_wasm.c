/* SwiftPM bridge to the shared ViNext RGBA SDF renderer. */
#if defined(__has_include)
#  if __has_include("../../../graphics_physics/sdf_wasm.c")
#    include "../../../graphics_physics/sdf_wasm.c"
#  else
#    include "../shared/graphics_physics/sdf_wasm.c"
#  endif
#else
#  include "../../../graphics_physics/sdf_wasm.c"
#endif
