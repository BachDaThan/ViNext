/* SwiftPM bridge to the shared ViNext C source: ../../../compression/bitnet.c */
#if defined(__has_include)
#  if __has_include("../../../compression/bitnet.c")
#    include "../../../compression/bitnet.c"
#  else
#    include "../shared/compression/bitnet.c"
#  endif
#else
#  include "../../../compression/bitnet.c"
#endif
