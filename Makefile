# TwitchU on the Biscotti engine in BISCOTTI. The build rules are the web app template's, in
# $(WIIU)/mk/webapp.mk, with app.cmake and content.cmake here:
#   make              the engine with the baseline JIT and the DFG in, then TwitchU.wuhb
#   make app          the wuhb alone, against the engine as it stands
#   make JSC_DFG=0 JSC_JIT=1  the baseline JIT only, in build-jit/
#   make JSC_DFG=0    neither JIT, in build-nojit/
#   make chat-test    the GamePad's chat screen on the Mac
#   make emote-test   the emote grid, its caches, its fetch queue, its card files and decoders on the Mac
#   make chat-render  the chat screens drawn to PNGs on the Mac
#   make agent-test   the user agent, the languages and the Miiverse post text on the Mac
#   make syntax       the console files through devkitPPC's compiler, -fsyntax-only
#   make page-check   see webapp.mk
# The Mac tests need no engine and no toolchain.

TARGET	:=	TwitchU
# The name on the Wii U Menu.
TITLE	:=	TwitchU
AUTHOR	:=	handyandy87
FFMPEG_SET	:=	web

# The engine release the app builds against. A published copy of the app carries it as a git
# submodule in biscotti/ at this tag.
BISCOTTI_URL	:=	https://github.com/handyandy87/Biscotti.git
BISCOTTI_TAG	:=	v0.2.0

# What the build and the tests read past the fixed set, so a published copy builds the same app.
EXPORT_FILES	:=	revival-root.crt syntax.sh branding test

# WIIU is the folder that holds mk/, and BISCOTTI the engine's.
TOPDIR	?=	$(CURDIR)
WIIU	:=	$(TOPDIR)
BISCOTTI	:=	$(TOPDIR)/biscotti

TESTS	:=	chat-test emote-test chat-render agent-test syntax

.PHONY: $(TESTS)

# The tests need no toolchain, so they run where DEVKITPRO isn't set.
ifneq ($(filter-out $(TESTS),$(or $(MAKECMDGOALS),all)),)
include $(WIIU)/mk/webapp.mk
endif

# Mac checks for the GamePad's chat screen: chat-test runs the state machine, its JSON and its log,
# then chat-viewer-test's messages, layout, flood and scrolling;
# emote-test runs the emote grid, its caches, its fetch queue, its card files and the PNG and JPEG decoders;
# chat-render draws the screens into build/chat-render (CHAT_RENDER_DIR=dir changes it) with
# the logo in CHAT_LOGO, whose placement it checks. chat-render
# needs MacPorts' cairo, and both need its libpng (PNG_FLAGS changes where it comes from). emote-test
# needs libjpeg too (JPEG_FLAGS).
CHAT_TEST := build/chat-test
CHAT_RENDER_DIR ?= build/chat-render
CHAT_LOGO ?= branding/chat-logo.png
PNG_FLAGS ?= -I/opt/local/include -L/opt/local/lib -lpng16
JPEG_FLAGS ?= -ljpeg
chat-test: $(BISCOTTI)/present/EngineSupport.h test/gamepad-chat-test.cpp test/chat-viewer-test.cpp test/chat-keyboard-test.cpp test/chat-pip-test.cpp test/chat-logo-test.cpp test/chat-prompt-test.cpp test/atomic-file-test.cpp src/ChatPrompt.h src/AtomicFile.h $(BISCOTTI)/present/CardFile.h src/ChatLogo.h src/ChatPip.h src/ChatFieldKeys.h $(BISCOTTI)/present/PageKeyboard.h $(BISCOTTI)/port/Source/WebKitLegacy/wiiu/FieldTap.h src/GamePadChat.h src/ChatLayout.h src/ChatLog.h src/ChatJSON.h src/ChatMessages.h src/ChatScroll.h src/ChatText.h src/ChatPressed.h src/EmoteGrid.h src/EmoteImages.h
	mkdir -p $(CHAT_TEST)
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -I$(BISCOTTI)/present -o $(CHAT_TEST)/gamepad-chat-test test/gamepad-chat-test.cpp
	$(CHAT_TEST)/gamepad-chat-test
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -o $(CHAT_TEST)/chat-viewer-test test/chat-viewer-test.cpp
	$(CHAT_TEST)/chat-viewer-test
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -I$(BISCOTTI)/present -I$(BISCOTTI)/port/Source/WebKitLegacy/wiiu -o $(CHAT_TEST)/chat-keyboard-test test/chat-keyboard-test.cpp
	$(CHAT_TEST)/chat-keyboard-test
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -o $(CHAT_TEST)/chat-pip-test test/chat-pip-test.cpp
	$(CHAT_TEST)/chat-pip-test
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -o $(CHAT_TEST)/chat-logo-test test/chat-logo-test.cpp
	$(CHAT_TEST)/chat-logo-test
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -o $(CHAT_TEST)/chat-prompt-test test/chat-prompt-test.cpp
	$(CHAT_TEST)/chat-prompt-test
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -I$(BISCOTTI)/present -I$(BISCOTTI)/port/Source/WebKitLegacy/wiiu -o $(CHAT_TEST)/atomic-file-test test/atomic-file-test.cpp
	$(CHAT_TEST)/atomic-file-test

# The user agent's default and its TWITCHU_UA overrides, against the gate's pattern, the
# languages the engine gets at start, and the Miiverse post text at its 200 unit limit.
agent-test: test/user-agent-test.cpp src/UserAgent.h test/languages-test.cpp src/Languages.h src/EngineThread.cpp test/post-text-test.cpp src/PostText.h
	mkdir -p $(CHAT_TEST)
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -o $(CHAT_TEST)/user-agent-test test/user-agent-test.cpp
	$(CHAT_TEST)/user-agent-test
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -o $(CHAT_TEST)/languages-test test/languages-test.cpp
	$(CHAT_TEST)/languages-test src/EngineThread.cpp
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -o $(CHAT_TEST)/post-text-test test/post-text-test.cpp
	$(CHAT_TEST)/post-text-test

emote-test: test/emote-grid-test.cpp test/emote-queue-test.cpp test/emote-files-test.cpp src/EmoteFiles.h src/AtomicFile.h $(BISCOTTI)/present/CardFile.h src/EmotePng.cpp src/EmoteJpeg.cpp src/EmotePng.h src/EmoteCache.h src/EmoteWork.h src/EmoteGrid.h src/EmoteImages.h src/GamePadChat.h src/ChatLayout.h
	mkdir -p $(CHAT_TEST)
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -I$(BISCOTTI)/present -I$(BISCOTTI)/media -o $(CHAT_TEST)/emote-grid-test test/emote-grid-test.cpp src/EmotePng.cpp src/EmoteJpeg.cpp $(PNG_FLAGS) $(JPEG_FLAGS)
	$(CHAT_TEST)/emote-grid-test
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -o $(CHAT_TEST)/emote-queue-test test/emote-queue-test.cpp
	$(CHAT_TEST)/emote-queue-test
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -I$(BISCOTTI)/present -o $(CHAT_TEST)/emote-files-test test/emote-files-test.cpp
	$(CHAT_TEST)/emote-files-test

chat-render: test/chat-render.cpp $(BISCOTTI)/present/TextMeasure.h src/ChatScreen.cpp src/ChatScreen.h src/ChatPip.h src/ChatLogo.h branding/chat-logo.png src/EmotePng.cpp src/GamePadChat.h src/ChatLayout.h src/ChatLog.h src/ChatJSON.h src/ChatMessages.h src/ChatScroll.h src/ChatText.h src/ChatPressed.h src/EmoteGrid.h src/EmoteImages.h
	mkdir -p $(CHAT_TEST) $(CHAT_RENDER_DIR)
	c++ -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -I$(BISCOTTI)/present -I/opt/local/include/cairo -o $(CHAT_TEST)/chat-render test/chat-render.cpp src/ChatScreen.cpp src/EmotePng.cpp -L/opt/local/lib -lcairo $(PNG_FLAGS)
	$(CHAT_TEST)/chat-render $(CHAT_RENDER_DIR) $(CHAT_LOGO)

# The console's half, checked without linking it: each source against wut and devkitPPC. Nothing runs.
syntax:
	BISCOTTI=$(BISCOTTI) sh syntax.sh
