/* SwiftPM bridge to the shared ViNext SDF renderer. */
#if defined(__has_include)
#  if __has_include("../../../graphics_physics/sdf.c")
#    include "../../../graphics_physics/sdf.c"
#  else
#    include "../shared/graphics_physics/sdf.c"
#  endif
#else
#  include "../../../graphics_physics/sdf.c"
#endif
