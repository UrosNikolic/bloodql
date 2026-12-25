"""A screen reader for the checks. It runs on a bus of its own, which can start nothing but the accessibility registry."""
import json, os, subprocess, sys, time

LAUNCHER = "/usr/lib/at-spi-bus-launcher"
CONFIG = """<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN" "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig><type>session</type><listen>unix:path={path}</listen><auth>EXTERNAL</auth>
<policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>
"""


class Reader:
    def __init__(self, display, on=True):
        folder = display.folder
        path = os.path.join(folder, "session-bus")
        with open(os.path.join(folder, "session.conf"), "w") as f:
            f.write(CONFIG.format(path=path))
        # The settings of the person are never read or written.
        self.env = {**display.env, "DBUS_SESSION_BUS_ADDRESS": f"unix:path={path}", "GSETTINGS_BACKEND": "memory", "HOME": folder, "XDG_CONFIG_HOME": folder}
        self.started = [subprocess.Popen(["dbus-daemon", "--nofork", "--config-file", os.path.join(folder, "session.conf")], env=self.env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)]
        for _ in range(100):
            if os.path.exists(path):
                break
            time.sleep(0.02)
        display.env["DBUS_SESSION_BUS_ADDRESS"] = self.env["DBUS_SESSION_BUS_ADDRESS"]
        self.talk = None
        if on:
            self.turn_on()

    def turn_on(self):
        self.started.append(subprocess.Popen([LAUNCHER, "--launch-immediately"], env=self.env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        for _ in range(100):
            if self.switch(True):
                break
            time.sleep(0.05)
        self.talk = subprocess.Popen([sys.executable, os.path.abspath(__file__)], env=self.env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

    def switch(self, on):
        return subprocess.run(["busctl", "--address=" + self.env["DBUS_SESSION_BUS_ADDRESS"], "set-property", "org.a11y.Bus", "/org/a11y/bus", "org.a11y.Status", "IsEnabled", "b", "true" if on else "false"],
                              env=self.env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0

    def ask(self, what, *rest):
        self.talk.stdin.write(json.dumps([what, *rest]) + "\n")
        self.talk.stdin.flush()
        return json.loads(self.talk.stdout.readline())

    def close(self):
        for one in ([self.talk] if self.talk else []) + self.started[::-1]:
            one.terminate()
            one.wait()


def serve():
    import gi
    gi.require_version("Atspi", "2.0")
    from gi.repository import Atspi, GLib
    Atspi.init()
    # Everything is asked for again, so what is checked is what the app says now.
    Atspi.set_timeout(3000, 3000)
    heard = []
    kept = {}

    def hear(event):
        try:
            heard.append([event.type, event.source.get_name() or "", event.detail1, str(event.any_data) if isinstance(event.any_data, str) else ""])
        except Exception as error:
            heard.append([event.type, "?" + str(error), event.detail1, ""])

    listener = Atspi.EventListener.new(hear)
    for name in ("object:state-changed", "object:children-changed", "object:text-changed", "object:text-caret-moved", "object:text-selection-changed", "object:property-change", "object:announcement", "window"):
        listener.register(name)

    def settle(seconds=0.05):
        until = time.time() + seconds
        while time.time() < until:
            while GLib.MainContext.default().iteration(False):
                pass
            time.sleep(0.005)

    def app():
        desk = Atspi.get_desktop(0)
        desk.clear_cache()
        for i in range(desk.get_child_count()):
            one = desk.get_child_at_index(i)
            if one and one.get_child_count() > 0:
                return one

    names = ("CHECKED", "EXPANDED", "SELECTED", "FOCUSED", "FOCUSABLE", "ACTIVE", "SENSITIVE")

    def one_line(node, depth):
        states = node.get_state_set()
        kept[len(kept)] = node
        box = node.get_component_iface() and node.get_extents(Atspi.CoordType.WINDOW)
        return {"key": len(kept) - 1, "depth": depth, "role": node.get_role_name(), "name": node.get_name() or "", "about": node.get_description() or "",
                "states": [n for n in names if states.contains(getattr(Atspi.StateType, n))], "box": [box.x, box.y, box.width, box.height] if box else None,
                "text": Atspi.Text.get_text(node, 0, -1) if node.get_role_name() == "entry" else ""}

    def walk(node, depth, out):
        out.append(one_line(node, depth))
        for i in range(node.get_child_count()):
            child = node.get_child_at_index(i)
            if child:
                walk(child, depth + 1, out)

    for line in sys.stdin:
        ask = json.loads(line)
        settle()
        back = None
        try:
            if ask[0] == "tree":
                kept.clear()
                top = app()
                back = []
                if top:
                    top.clear_cache()
                    walk(top, 0, back)
            elif ask[0] == "heard":
                back = heard[:]
                heard.clear()
            elif ask[0] == "press":
                back = kept[ask[1]].get_action_iface().do_action(0)
            elif ask[0] == "focus":
                back = kept[ask[1]].get_component_iface().grab_focus()
        except Exception as error:
            back = {"error": repr(error)}
        print(json.dumps(back), flush=True)


if __name__ == "__main__":
    serve()
