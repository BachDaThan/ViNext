/* SwiftPM bridge to the shared ViNext C source: ../../../security/sha3.c */
#if defined(__has_include)
#  if __has_include("../../../security/sha3.c")
#    include "../../../security/sha3.c"
#  else
#    include "../shared/security/sha3.c"
#  endif
#else
#  include "../../../security/sha3.c"
#endif
