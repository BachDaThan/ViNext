/* SwiftPM bridge to the shared ViNext C source: ../../../core/mem_defrag.c */
#if defined(__has_include)
#  if __has_include("../../../core/mem_defrag.c")
#    include "../../../core/mem_defrag.c"
#  else
#    include "../shared/core/mem_defrag.c"
#  endif
#else
#  include "../../../core/mem_defrag.c"
#endif
