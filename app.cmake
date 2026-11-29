# What TwitchU adds to the web app build in mk/webapp: the WAV reader behind the boot jingle, nn_olv
# as a launch import, so the Miiverse post screen reaches the revival, the allocation timing wrappers
# and its own code area budgets.
target_sources(${APP_NAME} PRIVATE "${MEDIA}/audio/Wav.cpp")
include("${ENGINE_DIR}/olv-import/olv-import.cmake")
biscotti_olv_import(${APP_NAME})
# Allocation timing for the player's trace: the link sends malloc, free, realloc, calloc and memalign
# through libwiiucompat's timing wrappers. On whenever the libwiiucompat here has them, so a deps
# build from before them still links, and the build configures again when it changes. A release
# build turns it off with -DMALLOC_TIMING=OFF.
option(MALLOC_TIMING "link allocations through libwiiucompat's timing wrappers when it has them" ON)
set(WIIUCOMPAT "${DEPS_PREFIX}/lib/libwiiucompat.a")
set(MALLOC_WRAPPERS "")
if(MALLOC_TIMING AND EXISTS "${WIIUCOMPAT}")
    file(STRINGS "${WIIUCOMPAT}" MALLOC_WRAPPERS LIMIT_COUNT 1 REGEX "__wrap_memalign")
endif()
if(MALLOC_WRAPPERS)
    target_link_options(${APP_NAME} PRIVATE -Wl,--wrap=malloc,--wrap=free,--wrap=realloc,--wrap=calloc,--wrap=memalign)
    message(STATUS "Allocation timing: on")
else()
    message(STATUS "Allocation timing: off")
endif()
if(EXISTS "${WIIUCOMPAT}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${WIIUCOMPAT}")
endif()
# The linked size rounded up, plus 1.0 MiB, then 1.0 less for the OpenSSL and SQLite cuts and JSC's
# cold directories at -Os, which ffmpeg_set gives back when they're off. The regexp JIT takes about
# 0.15 MiB of it, the baseline JIT about 1.4 more and the DFG about 3.2 more again. Raising one past
# 58 needs a look at what grew.
set(CODEAREA_BUDGET_MIB 51.2)
set(CODEAREA_JIT_BUDGET_MIB 52.2)
set(CODEAREA_DFG_BUDGET_MIB 55.4)
