/* SwiftPM bridge to the shared ViNext C source: ../../../ai_train/hdc.c */
#if defined(__has_include)
#  if __has_include("../../../ai_train/hdc.c")
#    include "../../../ai_train/hdc.c"
#  else
#    include "../shared/ai_train/hdc.c"
#  endif
#else
#  include "../../../ai_train/hdc.c"
#endif
