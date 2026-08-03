DESTDIR ?=

.PHONY: build check install uninstall

build:
	npm run bundle

check:
	npm run check

install: build
	install -Dm644 build/hgs.js "$(DESTDIR)/usr/share/hgs/hgs.js"
	install -Dm755 build/hgs "$(DESTDIR)/usr/bin/hgs"
	install -Dm644 build/hgs-surfaces.js "$(DESTDIR)/usr/share/hgs/hgs-surfaces.js"
	install -Dm755 build/hgs-surfaces "$(DESTDIR)/usr/libexec/hgs/hgs-surfaces"
	install -Dm644 build/hgs-settings.js "$(DESTDIR)/usr/share/hgs/hgs-settings.js"
	install -Dm755 build/hgs-settings "$(DESTDIR)/usr/libexec/hgs/hgs-settings"
	install -Dm644 distro/applications/io.github.coastlinesec.hgs.Settings.desktop "$(DESTDIR)/usr/share/applications/io.github.coastlinesec.hgs.Settings.desktop"
	install -Dm644 distro/systemd/hgs.service "$(DESTDIR)/usr/lib/systemd/user/hgs.service"
	install -Dm644 README.md "$(DESTDIR)/usr/share/doc/hgs/README.md"

uninstall:
	rm -f "$(DESTDIR)/usr/share/hgs/hgs.js"
	rm -f "$(DESTDIR)/usr/bin/hgs"
	rm -f "$(DESTDIR)/usr/share/hgs/hgs-surfaces.js"
	rm -f "$(DESTDIR)/usr/libexec/hgs/hgs-surfaces"
	rm -f "$(DESTDIR)/usr/share/hgs/hgs-settings.js"
	rm -f "$(DESTDIR)/usr/libexec/hgs/hgs-settings"
	rm -f "$(DESTDIR)/usr/share/applications/io.github.coastlinesec.hgs.Settings.desktop"
	rm -f "$(DESTDIR)/usr/lib/systemd/user/hgs.service"
	rm -f "$(DESTDIR)/usr/share/doc/hgs/README.md"
	-rmdir --ignore-fail-on-non-empty "$(DESTDIR)/usr/share/hgs" "$(DESTDIR)/usr/libexec/hgs" "$(DESTDIR)/usr/share/doc/hgs"
