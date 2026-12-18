/* SwiftPM bridge to the shared ViNext C source: ../../../targets/phantom_launcher.c */
#if defined(__has_include)
#  if __has_include("../../../targets/phantom_launcher.c")
#    include "../../../targets/phantom_launcher.c"
#  else
#    include "../shared/targets/phantom_launcher.c"
#  endif
#else
#  include "../../../targets/phantom_launcher.c"
#endif
