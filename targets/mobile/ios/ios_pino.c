/* SwiftPM bridge to the shared ViNext C source: ../../../graphics_physics/pino.c */
#if defined(__has_include)
#  if __has_include("../../../graphics_physics/pino.c")
#    include "../../../graphics_physics/pino.c"
#  else
#    include "../shared/graphics_physics/pino.c"
#  endif
#else
#  include "../../../graphics_physics/pino.c"
#endif
