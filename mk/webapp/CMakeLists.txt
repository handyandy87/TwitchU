# A web app on the Biscotti engine, linked against the engine's WiiU build. mk/webapp.mk runs it
# with APP_DIR, the app's folder, APP_NAME, its TARGET, APP_TITLE, APP_AUTHOR, FFMPEG_SET,
# ENGINE_DIR and ENGINE_BUILD. An app that needs more has two optional files in its folder:
# app.cmake, read once the target exists (more sources, and CODEAREA_*_BUDGET_MIB when the defaults
# don't fit), and content.cmake, read once the page and NOTICE are in CONTENT_DIR (more files for
# the wuhb, or APP_ICON, APP_TVSPLASH and APP_DRCSPLASH when the pictures aren't in data/).
cmake_minimum_required(VERSION 3.20)
project(webapp C CXX)

foreach(required APP_DIR APP_NAME ENGINE_DIR ENGINE_BUILD)
    if(NOT ${required})
        message(FATAL_ERROR "${required} isn't set; build through the app's Makefile")
    endif()
endforeach()
if(NOT APP_TITLE)
    set(APP_TITLE "${APP_NAME}")
endif()
if(NOT APP_AUTHOR)
    set(APP_AUTHOR "${APP_NAME}")
endif()
if(NOT FFMPEG_SET)
    set(FFMPEG_SET web)
endif()
# In lowercase, the app's folder on the SD card, sd:/wiiu/<name>, its folder in the content and its
# log lines' prefix.
string(TOLOWER "${APP_NAME}" APP_FOLDER)
if(NOT EXISTS "${ENGINE_BUILD}/lib/libWebKitLegacy.a")
    message(FATAL_ERROR "no engine in ${ENGINE_BUILD}; make engine builds it")
endif()

# Before the target, so the app's own sources assemble through espresso/as like the engine's.
include("${ENGINE_DIR}/espresso/espresso.cmake")
set(ENGINE_SOURCE "${ENGINE_DIR}/src/webkitty/Source")
set(ICU_PREFIX "${ENGINE_DIR}/build/icu-wiiu-install")
set(DEPS_PREFIX "${ENGINE_DIR}/build/deps-wiiu")
set(MEDIA "${ENGINE_DIR}/media")

find_package(Python3 REQUIRED COMPONENTS Interpreter)

# The players behind <video> and <audio> come from the engine's media/, and the engine itself plays
# MSE and Web Audio through the demuxers and audio output in it.
file(GLOB APP_SOURCES CONFIGURE_DEPENDS "${APP_DIR}/src/*.cpp")
add_executable(${APP_NAME}
    ${APP_SOURCES}
    "${ENGINE_DIR}/present/IdleScreen.cpp"
    "${ENGINE_DIR}/present/IdleCard.cpp"
    "${ENGINE_DIR}/present/BootImage.cpp"
    "${ENGINE_DIR}/present/Screen.cpp"
    "${ENGINE_DIR}/present/GamePadInput.cpp"
    "${ENGINE_DIR}/present/Heartbeat.cpp"
    "${ENGINE_DIR}/present/profiler.cpp"
    "${MEDIA}/ElementPlayers.cpp"
    "${MEDIA}/ElementRouter.cpp"
    "${MEDIA}/PagePlayer.cpp"
    "${MEDIA}/Router.cpp"
    "${MEDIA}/StreamPlayer.cpp"
    "${MEDIA}/FfmpegBackend.cpp"
    "${MEDIA}/VodReader.cpp"
    "${MEDIA}/CurlRangeFetcher.cpp"
    "${MEDIA}/HardwareH264.cpp"
    "${MEDIA}/SoftwareVideo.cpp"
    "${MEDIA}/FakeVideo.cpp"
    "${MEDIA}/FfmpegVideo.cpp"
    "${MEDIA}/ThreadWatch.cpp"
    "${MEDIA}/HlsStream.cpp"
    "${MEDIA}/Hls.cpp"
    "${MEDIA}/HlsSubtitles.cpp"
    "${MEDIA}/WebVtt.cpp"
    "${MEDIA}/Cea608.cpp"
    "${MEDIA}/CurlFetcher.cpp"
    "${MEDIA}/TsDemuxer.cpp"
    "${MEDIA}/H264.cpp"
    "${MEDIA}/Mpeg2.cpp"
    "${MEDIA}/moonlight/decode.c")
# The console browser's UI sounds for taps and keys, read from its title at start.
include("${ENGINE_DIR}/present/ui-sounds.cmake")
add_ui_sounds(${APP_NAME})
# The Wii Remotes and Pro Controllers, for an app that adds them.
include("${ENGINE_DIR}/present/wiimote.cmake")
add_wiimote(${APP_NAME})
# A web app on the engine; app.cmake can set another code area type from webkit/app-types.txt.
set(CODEAREA_TYPE web)
if(EXISTS "${APP_DIR}/app.cmake")
    include("${APP_DIR}/app.cmake")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${APP_DIR}/app.cmake")
endif()
set_target_properties(${APP_NAME} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(${APP_NAME} PRIVATE -O2 -Wall)
target_compile_definitions(${APP_NAME} PRIVATE "APP_NAME=\"${APP_NAME}\"" "APP_TITLE=\"${APP_TITLE}\"" "APP_FOLDER=\"${APP_FOLDER}\"")
target_include_directories(${APP_NAME} PRIVATE "${APP_DIR}/src" "${ENGINE_DIR}/port/Source/WebKitLegacy/wiiu"
    "${ENGINE_SOURCE}/WebKitLegacy/wiiu" "${DEPS_PREFIX}/include/cairo" "${DEPS_PREFIX}/include/freetype2"
    "${DEPS_PREFIX}/include" "${ENGINE_DIR}/present" "${MEDIA}" "${ENGINE_DIR}/deps/compat")
# libwiiucompat's __wrap_abort logs the call stack to the system log and log.txt before wut's abort
# takes the console down.
target_link_options(${APP_NAME} PRIVATE -Wl,--wrap=abort)

set(DEPS_LIBRARIES cairo pixman-1 fontconfig freetype harfbuzz-icu harfbuzz png16 jpeg webpdemux webp sharpyuv
    woff2dec woff2common brotlidec brotlicommon xml2 sqlite3 curl nghttp2 ssl crypto psl avformat avcodec swresample avutil wiiucompat)
list(TRANSFORM DEPS_LIBRARIES PREPEND "${DEPS_PREFIX}/lib/lib")
list(TRANSFORM DEPS_LIBRARIES APPEND ".a")

# One group, since the engine's libraries and theirs call into each other in both directions.
target_link_libraries(${APP_NAME} PRIVATE
    -Wl,--start-group
    "${ENGINE_BUILD}/lib/libWebKitLegacy.a"
    "${ENGINE_BUILD}/lib/libWebCore.a"
    "${ENGINE_BUILD}/lib/libPAL.a"
    "${ENGINE_BUILD}/lib/libJavaScriptCore.a"
    "${ENGINE_BUILD}/lib/libWTF.a"
    ${DEPS_LIBRARIES}
    "${ICU_PREFIX}/lib/libicui18n.a"
    "${ICU_PREFIX}/lib/libicuuc.a"
    "${ICU_PREFIX}/lib/libicudata.a"
    "${DEVKITPRO}/portlibs/ppc/lib/libz.a"
    -Wl,--end-group
)

# OpenSSL seeds its DRBG from libwiiucompat's getentropy but refers to it only weakly, which pulls
# nothing out of an archive. Without it every TLS handshake fails with "Insufficient randomness".
target_link_options(${APP_NAME} PRIVATE -Wl,--require-defined=getentropy)

# Run before elf2rpl, and each deletes the ELF when it fails: a section aligned past what the loader
# gives its segment gets the whole RPX refused on the console, an __init or __fini that calls
# through a stub inside itself runs its table forever, a stub in front of libgcc's register save
# helpers corrupts the saved CR of every function that calls it, and a stwcx. without a dcbst in
# front of it isn't atomic between Espresso's cores. check-stwcx.py reads the link's map for the
# object or archive member each function is from.
target_link_options(${APP_NAME} PRIVATE "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${APP_NAME}.map")
# With stwcx-allow.txt in the engine's folder (check-stwcx.py --write-allowlist writes one from a
# link), the check also fails when the prebuilt archives let through more than the file lists.
set(STWCX_ALLOW "")
if(EXISTS "${ENGINE_DIR}/stwcx-allow.txt")
    set(STWCX_ALLOW --allowlist "${ENGINE_DIR}/stwcx-allow.txt")
endif()
add_custom_command(TARGET ${APP_NAME} POST_BUILD
    COMMAND "${Python3_EXECUTABLE}" "${ENGINE_DIR}/jsctest/check-alignment.py" "$<TARGET_FILE:${APP_NAME}>"
    COMMAND "${Python3_EXECUTABLE}" "${ENGINE_DIR}/check-crt-calls.py" "$<TARGET_FILE:${APP_NAME}>"
    COMMAND "${Python3_EXECUTABLE}" "${ENGINE_DIR}/check-savres-calls.py" "$<TARGET_FILE:${APP_NAME}>"
    COMMAND "${Python3_EXECUTABLE}" "${ENGINE_DIR}/check-stwcx.py" "$<TARGET_FILE:${APP_NAME}>" "${CMAKE_CURRENT_BINARY_DIR}/${APP_NAME}.map" ${STWCX_ALLOW}
    VERBATIM)

# Prints how much of the loader's 64 MiB code area the app takes, warns past 58 MiB and deletes the
# ELF past 62 MiB, then checks malloc's lock.
add_custom_command(TARGET ${APP_NAME} POST_BUILD
    COMMAND "${Python3_EXECUTABLE}" "${ENGINE_DIR}/check-codearea.py" "$<TARGET_FILE:${APP_NAME}>"
    COMMAND "${CMAKE_COMMAND}" -E env "NM=${CMAKE_NM}" "${Python3_EXECUTABLE}" "${ENGINE_DIR}/check-malloc-lock.py" "$<TARGET_FILE:${APP_NAME}>"
    VERBATIM)

# The FFmpeg codecs the app registers, and the code area it may take with the DFG in: the engine's
# own size with JSC's JITs, the media layer and about 4 MiB for the app.
include("${ENGINE_DIR}/ffmpeg-set.cmake")
foreach(budget CODEAREA_BUDGET_MIB:51.2 CODEAREA_JIT_BUDGET_MIB:52.2 CODEAREA_DFG_BUDGET_MIB:55.5)
    string(REPLACE ":" ";" budget "${budget}")
    list(GET budget 0 budget_name)
    list(GET budget 1 budget_default)
    if(NOT DEFINED ${budget_name})
        set(${budget_name} ${budget_default})
    endif()
endforeach()
ffmpeg_set(${APP_NAME} ${FFMPEG_SET})

# The app's /vol/content: the page in data/web under the app's folder, the content's env.txt, the
# NOTICE, ICU's data and the images WebCore asks for by name in resources/, and Mozilla's roots, as
# the engine's fetch.sh gets them from curl, for HTTPS.
set(CA_BUNDLE "${ENGINE_DIR}/src/cacert-2026-09-25.pem" CACHE FILEPATH "PEM root certificates, shipped as ca-bundle.crt")
set(CONTENT_DIR "${CMAKE_CURRENT_BINARY_DIR}/content")
# Everything in it comes from this configure, so it starts empty, and the wuhb never packs a file an
# earlier configure put there.
file(REMOVE_RECURSE "${CONTENT_DIR}")
file(MAKE_DIRECTORY "${CONTENT_DIR}/resources" "${CONTENT_DIR}/${APP_FOLDER}")
file(GLOB_RECURSE PAGE_FILES CONFIGURE_DEPENDS RELATIVE "${APP_DIR}/data/web" "${APP_DIR}/data/web/*")
foreach(page ${PAGE_FILES})
    configure_file("${APP_DIR}/data/web/${page}" "${CONTENT_DIR}/${APP_FOLDER}/${page}" COPYONLY)
endforeach()
if(EXISTS "${APP_DIR}/data/env.txt")
    configure_file("${APP_DIR}/data/env.txt" "${CONTENT_DIR}/env.txt" COPYONLY)
endif()
if(EXISTS "${APP_DIR}/NOTICE")
    configure_file("${APP_DIR}/NOTICE" "${CONTENT_DIR}/NOTICE" COPYONLY)
endif()
if(EXISTS "${APP_DIR}/content.cmake")
    include("${APP_DIR}/content.cmake")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${APP_DIR}/content.cmake")
endif()
foreach(image missingImage panIcon textAreaResizeCorner)
    configure_file("${ENGINE_SOURCE}/WebCore/Resources/${image}.png" "${CONTENT_DIR}/resources/${image}.png" COPYONLY)
endforeach()
# ICU's full data, for Intl. ICU_DATA_LEAN=ON packs the data without the trees in the engine's
# icu/lean.txt, about 1.3 MiB less read at start, for a page that uses no Intl.
option(ICU_DATA_LEAN "Pack ICU data without the trees in icu/lean.txt" OFF)
if(ICU_DATA_LEAN)
    set(ICU_DATA "${ICU_PREFIX}/share/icu/70.1/icudt70b-lean.dat")
else()
    set(ICU_DATA "${ICU_PREFIX}/share/icu/70.1/icudt70b.dat")
endif()
if(NOT EXISTS "${ICU_DATA}")
    message(FATAL_ERROR "${ICU_DATA} isn't there; make icu-wiiu in the engine builds it")
endif()
configure_file("${ICU_DATA}" "${CONTENT_DIR}/resources/icudt70b.dat" COPYONLY)
if(EXISTS "${CA_BUNDLE}")
    configure_file("${CA_BUNDLE}" "${CONTENT_DIR}/ca-bundle.crt" COPYONLY)
else()
    message(WARNING "No ${CA_BUNDLE}, so HTTPS servers won't load. Run the engine's fetch.sh, or set CA_BUNDLE to a PEM bundle.")
endif()

wut_create_rpx(${APP_NAME})
include("${ENGINE_DIR}/slim-rpx.cmake")
slim_rpx(${APP_NAME})
# The Menu icon (128x128) and the boot screens (1280x720 for the TV, 854x480 for the GamePad). An
# app that sets APP_NO_SPLASH in content.cmake has no boot screens and draws its own first frame.
foreach(picture ICON:icon TVSPLASH:boot-tv DRCSPLASH:boot-drc)
    string(REPLACE ":" ";" picture "${picture}")
    list(GET picture 0 picture_kind)
    list(GET picture 1 picture_file)
    if(NOT APP_${picture_kind})
        set(APP_${picture_kind} "${APP_DIR}/data/${picture_file}.png")
    endif()
endforeach()
set(SPLASH "")
if(NOT APP_NO_SPLASH)
    # The same boot screens in /vol/content, which the app draws as its first frame.
    configure_file("${APP_TVSPLASH}" "${CONTENT_DIR}/boot-tv.png" COPYONLY)
    configure_file("${APP_DRCSPLASH}" "${CONTENT_DIR}/boot-drc.png" COPYONLY)
    set(SPLASH TVSPLASH "${APP_TVSPLASH}" DRCSPLASH "${APP_DRCSPLASH}")
endif()
wut_create_wuhb(${APP_NAME} CONTENT "${CONTENT_DIR}" NAME "${APP_TITLE}" SHORTNAME "${APP_TITLE}" AUTHOR "${APP_AUTHOR}"
    ICON "${APP_ICON}" ${SPLASH})
