/* SwiftPM bridge to the shared ViNext C source: ../../../targets/phantom_language.c */
#if defined(__has_include)
#  if __has_include("../../../targets/phantom_language.c")
#    include "../../../targets/phantom_language.c"
#  else
#    include "../shared/targets/phantom_language.c"
#  endif
#else
#  include "../../../targets/phantom_language.c"
#endif
