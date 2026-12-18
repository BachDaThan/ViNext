/* SwiftPM bridge to the shared ViNext C source: ../../../targets/emit_backends.c */
#if defined(__has_include)
#  if __has_include("../../../targets/emit_backends.c")
#    include "../../../targets/emit_backends.c"
#  else
#    include "../shared/targets/emit_backends.c"
#  endif
#else
#  include "../../../targets/emit_backends.c"
#endif
