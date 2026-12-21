/* SwiftPM bridge to the shared ViNext C source: ../../../core/omni_num.c */
#if defined(__has_include)
#  if __has_include("../../../core/omni_num.c")
#    include "../../../core/omni_num.c"
#  else
#    include "../shared/core/omni_num.c"
#  endif
#else
#  include "../../../core/omni_num.c"
#endif
