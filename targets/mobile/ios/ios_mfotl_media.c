/* SwiftPM bridge to the freestanding MFOTL media policy gate. */
#if defined(__has_include)
#  if __has_include("../../../security/mfotl_media.c")
#    include "../../../security/mfotl_media.c"
#  else
#    include "../shared/security/mfotl_media.c"
#  endif
#else
#  include "../../../security/mfotl_media.c"
#endif
