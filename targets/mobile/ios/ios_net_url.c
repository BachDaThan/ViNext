/* SwiftPM bridge to the shared portable URL parser/resolver. */
#if defined(__has_include)
#  if __has_include("../../../targets/net_url.c")
#    include "../../../targets/net_url.c"
#  else
#    include "../shared/targets/net_url.c"
#  endif
#else
#  include "../../../targets/net_url.c"
#endif
