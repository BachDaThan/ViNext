/* SwiftPM bridge to the shared ViNext C source: ../../../targets/tts_formant.c */
#if defined(__has_include)
#  if __has_include("../../../targets/tts_formant.c")
#    include "../../../targets/tts_formant.c"
#  else
#    include "../shared/targets/tts_formant.c"
#  endif
#else
#  include "../../../targets/tts_formant.c"
#endif
