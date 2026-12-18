/* SwiftPM bridge to the shared ViNext C source: ../../../compression/entropy.c */
#if defined(__has_include)
#  if __has_include("../../../compression/entropy.c")
#    include "../../../compression/entropy.c"
#  else
#    include "../shared/compression/entropy.c"
#  endif
#else
#  include "../../../compression/entropy.c"
#endif
