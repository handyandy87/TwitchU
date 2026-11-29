# TwitchU's /vol/content on top of what the web app build packs: the jingle played with the boot
# screens, the logo the GamePad's chat screen draws where there's no video, the screensaver's
# wordmark, and the revival root the app hands the engine at start, the one root that vouches for
# my server's www.twitch.tv. The Menu icon and boot screens come from branding/.
configure_file("${APP_DIR}/branding/boot.wav" "${CONTENT_DIR}/boot.wav" COPYONLY)
configure_file("${APP_DIR}/branding/chat-logo.png" "${CONTENT_DIR}/chat-logo.png" COPYONLY)
configure_file("${APP_DIR}/branding/screensaver.png" "${CONTENT_DIR}/screensaver.png" COPYONLY)
configure_file("${APP_DIR}/revival-root.crt" "${CONTENT_DIR}/revival-root.crt" COPYONLY)
set(APP_ICON "${APP_DIR}/branding/icon.png")
set(APP_TVSPLASH "${APP_DIR}/branding/boot-tv.png")
set(APP_DRCSPLASH "${APP_DIR}/branding/boot-drc.png")
