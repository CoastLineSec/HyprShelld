DESTDIR ?=

.PHONY: build check install uninstall

build:
	npm run bundle

check:
	npm run check

install: build
	install -Dm644 build/hyprshelld.js "$(DESTDIR)/usr/share/hyprshelld/hyprshelld.js"
	install -Dm755 build/hyprshelld "$(DESTDIR)/usr/bin/hyprshelld"
	install -Dm644 build/hyprshelld-surfaces.js "$(DESTDIR)/usr/share/hyprshelld/hyprshelld-surfaces.js"
	install -Dm755 build/hyprshelld-surfaces "$(DESTDIR)/usr/libexec/hyprshelld/hyprshelld-surfaces"
	install -Dm644 build/hyprshelld-colord.js "$(DESTDIR)/usr/share/hyprshelld/hyprshelld-colord.js"
	install -Dm755 build/hyprshelld-colord "$(DESTDIR)/usr/libexec/hyprshelld/hyprshelld-colord"
	install -Dm644 build/hyprshelld-themed.js "$(DESTDIR)/usr/share/hyprshelld/hyprshelld-themed.js"
	install -Dm755 build/hyprshelld-themed "$(DESTDIR)/usr/libexec/hyprshelld/hyprshelld-themed"
	install -Dm644 node_modules/@material/material-color-utilities/LICENSE "$(DESTDIR)/usr/share/licenses/hyprshelld/material-color-utilities.txt"
	install -Dm644 build/hyprshelld-settings.js "$(DESTDIR)/usr/share/hyprshelld/hyprshelld-settings.js"
	install -Dm755 build/hyprshelld-settings "$(DESTDIR)/usr/bin/hyprshelld-settings"
	install -Dm644 distro/applications/io.github.coastlinesec.hyprshelld.Settings.desktop "$(DESTDIR)/usr/share/applications/io.github.coastlinesec.hyprshelld.Settings.desktop"
	install -Dm644 distro/systemd/hyprshelld.service "$(DESTDIR)/usr/lib/systemd/user/hyprshelld.service"
	install -Dm644 README.md "$(DESTDIR)/usr/share/doc/hyprshelld/README.md"

uninstall:
	rm -f "$(DESTDIR)/usr/share/hyprshelld/hyprshelld.js"
	rm -f "$(DESTDIR)/usr/bin/hyprshelld"
	rm -f "$(DESTDIR)/usr/share/hyprshelld/hyprshelld-surfaces.js"
	rm -f "$(DESTDIR)/usr/libexec/hyprshelld/hyprshelld-surfaces"
	rm -f "$(DESTDIR)/usr/share/hyprshelld/hyprshelld-colord.js"
	rm -f "$(DESTDIR)/usr/libexec/hyprshelld/hyprshelld-colord"
	rm -f "$(DESTDIR)/usr/share/hyprshelld/hyprshelld-themed.js"
	rm -f "$(DESTDIR)/usr/libexec/hyprshelld/hyprshelld-themed"
	rm -f "$(DESTDIR)/usr/share/licenses/hyprshelld/material-color-utilities.txt"
	rm -f "$(DESTDIR)/usr/share/hyprshelld/hyprshelld-settings.js"
	rm -f "$(DESTDIR)/usr/bin/hyprshelld-settings"
	rm -f "$(DESTDIR)/usr/share/applications/io.github.coastlinesec.hyprshelld.Settings.desktop"
	rm -f "$(DESTDIR)/usr/lib/systemd/user/hyprshelld.service"
	rm -f "$(DESTDIR)/usr/share/doc/hyprshelld/README.md"
	-rmdir --ignore-fail-on-non-empty "$(DESTDIR)/usr/share/hyprshelld" "$(DESTDIR)/usr/libexec/hyprshelld" "$(DESTDIR)/usr/share/doc/hyprshelld" "$(DESTDIR)/usr/share/licenses/hyprshelld"
