/* SwiftPM bridge to the shared ViNext C source. */
#if defined(__has_include)
#  if __has_include("../../../security/crash_telemetry.c")
#    include "../../../security/crash_telemetry.c"
#  else
#    include "../shared/security/crash_telemetry.c"
#  endif
#else
#  include "../../../security/crash_telemetry.c"
#endif
