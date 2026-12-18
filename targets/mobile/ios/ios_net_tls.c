/* SwiftPM bridge to the shared ViNext C source: ../../../targets/net_tls.c */
#if defined(__has_include)
#  if __has_include("../../../targets/net_tls.c")
#    include "../../../targets/net_tls.c"
#  else
#    include "../shared/targets/net_tls.c"
#  endif
#else
#  include "../../../targets/net_tls.c"
#endif
