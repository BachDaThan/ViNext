/* SwiftPM bridge to the shared ViNext C source: ../../../targets/audio_codec.c */
#if defined(__has_include)
#  if __has_include("../../../targets/audio_codec.c")
#    include "../../../targets/audio_codec.c"
#  else
#    include "../shared/targets/audio_codec.c"
#  endif
#else
#  include "../../../targets/audio_codec.c"
#endif
