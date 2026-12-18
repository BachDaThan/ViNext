/* SwiftPM bridge to the shared ViNext C source: ../../../graphics_physics/ntc.c */
#if defined(__has_include)
#  if __has_include("../../../graphics_physics/ntc.c")
#    include "../../../graphics_physics/ntc.c"
#  else
#    include "../shared/graphics_physics/ntc.c"
#  endif
#else
#  include "../../../graphics_physics/ntc.c"
#endif
