"""Real configd and GSettings on a private bus, with controlled portal peers."""
import os
import json
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import Gio, GLib

DESKTOP = 'org.freedesktop.portal.Desktop'
GTK = 'org.freedesktop.impl.portal.desktop.gtk'
PORTAL = 'org.freedesktop.portal.Settings'
IMPL = 'org.freedesktop.impl.portal.Settings'
PATH = '/org/freedesktop/portal/desktop'
GROUP = 'org.freedesktop.appearance'
KEY = 'color-scheme'
CONFIG = 'org.hyprshelld.Config1'
THEME = 'org.hyprshelld.Theme1'
SCHEMA = 'org.gnome.desktop.interface'


class Portal(dbus.service.Object):
    def __init__(self, bus):
        super().__init__(bus, PATH)
        self.settings = Gio.Settings.new(SCHEMA)
        self.settings.connect('changed::color-scheme', self.changed)
        self.value()
        self.gtk = dbus.service.BusName(GTK, bus)
        self.desktop = dbus.service.BusName(DESKTOP, bus)

    def value(self):
        return dbus.UInt32(self.settings.get_enum(KEY))

    def changed(self, *_):
        if self.mode != 'silent':
            self.SettingChanged(GROUP, KEY, self.value())

    @dbus.service.signal(PORTAL, signature='ssv')
    def SettingChanged(self, group, key, value):
        pass

    @dbus.service.method(PORTAL, in_signature='ss', out_signature='v')
    def ReadOne(self, group, key):
        assert (group, key) == (GROUP, KEY)
        return dbus.UInt32(2) if self.mode == 'different' else self.value()

    @dbus.service.method(IMPL, in_signature='ss', out_signature='v')
    def Read(self, group, key):
        assert (group, key) == (GROUP, KEY)
        return self.value()


def wait(condition, message):
    until = time.monotonic() + 6
    while time.monotonic() < until:
        if condition():
            return
        time.sleep(.04)
    raise AssertionError(message)


def exercise(configd, themed):
    DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    children = []

    def start(name, *args):
        child = subprocess.Popen(args)
        children.append(child)
        wait(lambda: bus.name_has_owner(name), name)
        return child

    def peer(name):
        path = '/' + name.replace('.', '/')
        return dbus.Interface(bus.get_object(name, path, follow_name_owner_changes=True), name)

    def backend():
        return subprocess.check_output(['gsettings', 'get', SCHEMA, KEY], text=True).strip("'\n")

    def has_user_value():
        # A fresh reader avoids the driver's cached keyfile snapshot.
        return subprocess.check_output([
            sys.executable, '-c', 'from gi.repository import Gio; '
            f'print(Gio.Settings.new("{SCHEMA}").get_user_value("{KEY}") is not None)'
        ], text=True).strip() == 'True'

    def state(expected):
        try:
            wait(lambda: monitor.GetStatus()['status'] == expected, expected)
        except AssertionError:
            print(dict(monitor.GetStatus()), flush=True)
            raise
        print(expected, backend(), flush=True)

    def toggle(enabled):
        config.SetApplicationThemesEnabled(enabled, properties.Get(CONFIG, 'Revision'))

    def portal(mode='normal'):
        return start(DESKTOP, sys.executable, '-B', __file__, '--portal', mode)

    try:
        assert not bus.name_has_owner(CONFIG) and not bus.name_has_owner(DESKTOP)
        worker = start(CONFIG, configd)
        config = peer(CONFIG)
        properties = dbus.Interface(config.proxy_object, dbus.PROPERTIES_IFACE)
        config.SetAppearanceMode('dark')
        assert properties.Get(CONFIG, 'EffectiveAppearanceMode') == 'dark'
        assert backend() == 'default'
        assert 'ApplicationThemesEnabled' in properties.GetAll(CONFIG), 'No saved application theme opt-in'
        writer = start(THEME, themed)
        monitor = peer(THEME)
        state('disabled')
        toggle(True)
        state('unavailable')
        assert backend() == 'default'
        provider = portal()
        state('synced')
        assert backend() == 'prefer-dark'
        config.SetAppearanceMode('light')
        wait(lambda: backend() == 'prefer-light', 'explicit light')
        state('synced')
        assert monitor.GetStatus()['desktop'] == 'light'
        config.SetAppearanceMode('automatic')
        state('following')
        subprocess.check_call(['gsettings', 'set', SCHEMA, KEY, 'default'])
        wait(lambda: monitor.GetStatus()['desktop'] == 'none', 'no preference')
        assert backend() == 'default'
        config.SetAppearanceMode('dark')
        state('overridden')
        assert backend() == 'default'
        monitor.Retry()
        wait(lambda: backend() == 'prefer-dark', 'explicit retry')
        state('synced')
        writer.kill()
        writer.wait()
        writer = start(THEME, themed)
        state('synced')
        toggle(False)
        state('disabled')
        assert backend() == 'prefer-dark' and monitor.GetStatus()['canRestore']
        monitor.Restore()
        wait(lambda: backend() == 'default', 'restore previous explicit default')
        assert has_user_value()
        subprocess.check_call(['gsettings', 'reset', SCHEMA, KEY])
        assert not has_user_value()
        toggle(True)
        wait(lambda: backend() == 'prefer-dark', 'publish after reset')
        state('synced')
        toggle(False)
        state('disabled')
        monitor.Restore()
        wait(lambda: backend() == 'default', 'restore prior absence')
        assert not has_user_value()
        provider.terminate()
        provider.wait()
        toggle(True)
        state('unavailable')
        provider = portal('different')
        state('unavailable')
        assert backend() == 'default'
        provider.terminate()
        provider.wait()
        provider = portal('silent')
        wait(lambda: backend() == 'prefer-dark', 'write despite missing acknowledgement')
        state('error')
        provider.terminate()
        provider.wait()
        provider = portal()
        state('synced')
        worker.terminate()
        worker.wait()
        state('waiting')
        worker = start(CONFIG, configd)
        state('synced')
        for mode in ['light', 'dark'] * 5 + ['light']:
            config.SetAppearanceMode(mode)
        wait(lambda: backend() == 'prefer-light', 'latest saved mode')
        state('synced')
        config.SetAppearanceAutomation('schedule', 'location', 1200, 420, 'manual', False, 0., 0.)
        config.SetAppearanceMode('automatic')
        state('waiting')
        assert backend() == 'prefer-light'
        config.SetAppearanceAutomation('schedule', 'time', 1200, 420, 'manual', False, 0., 0.)
        state('synced')
        assert backend() == 'prefer-' + properties.Get(CONFIG, 'EffectiveAppearanceMode')
        subprocess.check_call(['gsettings', 'set', SCHEMA, KEY, 'default'])
        state('overridden')
        toggle(False)
        state('disabled')
        assert not monitor.GetStatus()['canRestore']
        monitor.Restore()
        time.sleep(.25)
        assert backend() == 'default'

        # Retry while already matching must not acquire ownership. An override
        # after that point must survive restarting the optional service.
        config.SetAppearanceMode('dark')
        subprocess.check_call(['gsettings', 'set', SCHEMA, KEY, 'prefer-dark'])
        toggle(True)
        state('overridden')
        monitor.Retry()
        state('synced')
        subprocess.check_call(['gsettings', 'set', SCHEMA, KEY, 'prefer-light'])
        state('overridden')
        writer.kill()
        writer.wait()
        writer = start(THEME, themed)
        state('overridden')
        assert backend() == 'prefer-light'
        monitor.Retry()
        state('synced')
        assert backend() == 'prefer-dark'
        toggle(False)
        state('disabled')

        # Recreate interruptions on either side of committing the write.
        record = Path(os.environ['XDG_STATE_HOME'], 'hyprshelld/application-themes.json')
        writer.kill()
        writer.wait()
        saved = json.loads(record.read_text())
        assert saved['last'] == 'prefer-dark' and saved['previous'] == 'prefer-light'
        saved.update(last='', pending='prefer-dark')
        record.write_text(json.dumps(saved))
        writer = start(THEME, themed)
        state('disabled')
        assert monitor.GetStatus()['canRestore']
        writer.kill()
        writer.wait()
        saved = json.loads(record.read_text())
        saved.update(restoring=True)
        record.write_text(json.dumps(saved))
        subprocess.check_call(['gsettings', 'set', SCHEMA, KEY, 'prefer-light'])
        writer = start(THEME, themed)
        state('disabled')
        assert not monitor.GetStatus()['canRestore']
        assert backend() == 'prefer-light'
        writer.kill()
        writer.wait()
        record.write_text('{}')
        toggle(True)
        writer = start(THEME, themed)
        state('error')
        assert backend() == 'prefer-light'
        writer.kill()
        writer.wait()
        record.unlink()
        # A known schema and two agreeing providers aren't enough if the
        # selected route is different. This is a disposable fixture directory.
        route = Path(os.environ['XDG_CONFIG_HOME'], 'xdg-desktop-portal/portals.conf')
        route.write_text('[preferred]\ndefault=gtk\norg.freedesktop.impl.portal.Settings=none\n')
        writer = start(THEME, themed)
        state('unavailable')
        assert backend() == 'prefer-light'
        writer.kill()
        writer.wait()
        route.write_text('[preferred]\ndefault=hyprland;gtk\n')
        os.environ['GSETTINGS_BACKEND'] = 'null'
        writer = start(THEME, themed)
        state('unavailable')
        assert 'read-only' in monitor.GetStatus()['message']
        assert not monitor.GetStatus()['canRestore']
        os.environ['GSETTINGS_BACKEND'] = 'keyfile'
        assert backend() == 'prefer-light'
    finally:
        for child in reversed(children):
            if child.poll() is None:
                child.kill()
            child.wait()


if __name__ == '__main__':
    if sys.argv[1] in ('--portal', '--private'):
        if (os.environ.get('GSETTINGS_BACKEND') != 'keyfile' or
                os.environ.get('XDG_RUNTIME_DIR') != os.environ.get('HOME') or
                os.environ.get('DBUS_SYSTEM_BUS_ADDRESS') != 'unix:path=/dev/null'):
            raise SystemExit('Requires the private test runner')
    if sys.argv[1] == '--portal':
        DBusGMainLoop(set_as_default=True)
        service = Portal(dbus.SessionBus())
        service.mode = sys.argv[2]
        GLib.MainLoop().run()
    elif sys.argv[1] == '--private':
        exercise(*sys.argv[2:])
    else:
        with tempfile.TemporaryDirectory() as root:
            env = dict(os.environ, LC_ALL='C', HOME=root, XDG_RUNTIME_DIR=root, XDG_CURRENT_DESKTOP='Hyprland',
                       XDG_CONFIG_HOME=root + '/config', XDG_STATE_HOME=root + '/state',
                       XDG_DATA_HOME=root + '/data', XDG_CACHE_HOME=root + '/cache',
                       XDG_CONFIG_DIRS='/etc/xdg', XDG_DATA_DIRS='/usr/share',
                       GSETTINGS_BACKEND='keyfile', DBUS_SYSTEM_BUS_ADDRESS='unix:path=/dev/null')
            route = Path(root, 'config/xdg-desktop-portal/portals.conf')
            route.parent.mkdir(parents=True)
            route.write_text('[preferred]\ndefault=hyprland;gtk\n')
            subprocess.run([sys.argv[1], '--config-file=' + str(Path(__file__).with_name('no_activation_session.conf')),
                            '--', sys.executable, '-B', __file__, '--private', *sys.argv[2:]],
                           env=env, check=True)
