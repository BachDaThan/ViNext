/* SwiftPM bridge to the shared ViNext C source: ../../../core/soma_interoception.c */
#if defined(__has_include)
#  if __has_include("../../../core/soma_interoception.c")
#    include "../../../core/soma_interoception.c"
#  else
#    include "../shared/core/soma_interoception.c"
#  endif
#else
#  include "../../../core/soma_interoception.c"
#endif
