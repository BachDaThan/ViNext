/* SwiftPM bridge to the shared ViNext C source: ../../../ai_train/seal_bitnet.c */
#if defined(__has_include)
#  if __has_include("../../../ai_train/seal_bitnet.c")
#    include "../../../ai_train/seal_bitnet.c"
#  else
#    include "../shared/ai_train/seal_bitnet.c"
#  endif
#else
#  include "../../../ai_train/seal_bitnet.c"
#endif
