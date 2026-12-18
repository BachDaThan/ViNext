/* SwiftPM bridge to the shared ViNext C source: ../../../targets/phantom_device.c */
#if defined(__has_include)
#  if __has_include("../../../targets/phantom_device.c")
#    include "../../../targets/phantom_device.c"
#  else
#    include "../shared/targets/phantom_device.c"
#  endif
#else
#  include "../../../targets/phantom_device.c"
#endif
