/* SwiftPM bridge to the shared ViNext C source: ../../../targets/phantom_voice.c */
#if defined(__has_include)
#  if __has_include("../../../targets/phantom_voice.c")
#    include "../../../targets/phantom_voice.c"
#  else
#    include "../shared/targets/phantom_voice.c"
#  endif
#else
#  include "../../../targets/phantom_voice.c"
#endif
