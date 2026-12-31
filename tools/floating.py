"""A desktop that can expand a window. The off-screen one only tiles, so this stands between it and the app, passes everything on,
and answers the two requests of a double click on the top bar the way GNOME and KDE do. Restoring leaves the size to the app.
A bare one offers no title bars, like GNOME, and writes down what the app asks for instead."""
import array
import json
import os
import socket
import struct
import subprocess
import threading
import time

MAXIMIZED, ACTIVATED = 1, 4
OURS = 0xF0000000


class Floating:
    def __init__(self, display, bare=False):
        self.display, self.bare = display, bare
        self.path = os.path.join(display.folder, "wayland-floating")
        self.asked = []
        self.server = socket.socket(socket.AF_UNIX)
        self.server.bind(self.path)
        self.server.listen(4)
        threading.Thread(target=self.serve, daemon=True).start()

    def close(self):
        self.server.close()
        os.remove(self.path)

    def lift(self):
        """Takes the window out of the tiles, so it covers only a part of the screen."""
        for word in ("floating enable", "resize set 900 600", "move position 200 120"):
            subprocess.run(["swaymsg", word], env=self.display.env, capture_output=True, check=True)
        time.sleep(0.6)

    def size(self):
        """How large the window of the app is on the screen."""
        out = subprocess.run(["swaymsg", "-t", "get_tree", "-r"], env=self.display.env, capture_output=True, text=True).stdout
        places, found = [json.loads(out)], []
        while places:
            one = places.pop()
            places += one.get("nodes", []) + one.get("floating_nodes", [])
            if one.get("pid") and one.get("type") in ("con", "floating_con"):
                found.append((one["rect"]["x"], one["rect"]["y"], one["window_rect"]["width"], one["window_rect"]["height"]))
        return found

    def serve(self):
        while True:
            try:
                app, _ = self.server.accept()
            except OSError:
                return
            desk = socket.socket(socket.AF_UNIX)
            desk.connect(self.display.socket)
            Line(self, app, desk)


class Line:
    """One connection of the app. The graphics driver may open another, and the numbers of things begin anew in each."""

    def __init__(self, desk, app, real):
        self.desk, self.app = desk, app
        self.kinds, self.expanded = {1: "wl_display"}, False
        self.surface = self.top = 0
        self.serial = OURS
        self.turn = threading.Lock()
        threading.Thread(target=self.carry, args=(app, real, self.from_app), daemon=True).start()
        threading.Thread(target=self.carry, args=(real, app, self.from_desk), daemon=True).start()

    def carry(self, source, target, look):
        """Whole messages only, and the files that came along go with the first of them."""
        held, files = b"", array.array("i")
        while True:
            try:
                data, extra, _, _ = source.recvmsg(1 << 16, socket.CMSG_SPACE(4 * 64))
            except OSError:
                data, extra = b"", []
            if not data:
                for one in (source, target):
                    try:
                        one.shutdown(socket.SHUT_RDWR)
                    except OSError:
                        pass
                return
            for _, _, body in extra:
                files.frombytes(body[: len(body) - len(body) % 4])
            held += data
            out, own = b"", b""
            while len(held) >= 8:
                target_id, opcode, size = struct.unpack_from("<IHH", held)
                if len(held) < size:
                    break
                message, held = held[:size], held[size:]
                passed, answer = look(target_id, opcode, message)
                out, own = out + passed, own + answer
            try:
                if out:
                    lock = self.turn if target is self.app else threading.Lock()
                    with lock:
                        sent = target.sendmsg([out], [(socket.SOL_SOCKET, socket.SCM_RIGHTS, files)] if files else [])
                        target.sendall(out[sent:])
                    for one in files:
                        os.close(one)
                    files = array.array("i")
                if own:
                    with self.turn:
                        self.app.sendall(own)
            except OSError:
                return

    def from_app(self, who, opcode, message):
        kind, body = self.kinds.get(who, ""), message[8:]
        number = struct.unpack_from("<I", body)[0] if len(body) >= 4 else 0
        if kind == "wl_display" and opcode == 1:
            self.kinds[number] = "wl_registry"
        elif kind == "wl_registry" and opcode == 0:
            length = struct.unpack_from("<I", body, 4)[0]
            name = body[8 : 7 + length].decode()
            if name == "xdg_wm_base":
                self.kinds[struct.unpack_from("<I", body, len(body) - 4)[0]] = name
        elif kind == "xdg_wm_base" and opcode == 2:
            self.kinds[number] = "xdg_surface"
        elif kind == "xdg_surface" and opcode == 1:
            self.kinds[number], self.top, self.surface = "xdg_toplevel", number, who
        elif kind == "xdg_surface" and opcode == 4 and number > OURS:
            return b"", b""
        elif kind == "xdg_toplevel" and opcode in (9, 10):
            self.expanded = opcode == 9
            self.desk.asked.append("expand" if self.expanded else "restore")
            return b"", self.told(*(self.desk.display.size if self.expanded else (0, 0)))
        elif kind == "xdg_toplevel" and opcode == 4:
            self.desk.asked.append("menu %d %d" % struct.unpack_from("<ii", body, 8))
        elif kind == "xdg_toplevel" and opcode in (5, 13):
            self.desk.asked.append("move" if opcode == 5 else "minimize")
        elif kind == "xdg_toplevel" and opcode == 6:
            self.desk.asked.append("resize %d" % struct.unpack_from("<I", body, 8))
        return message, b""

    def told(self, width, height):
        """Size and states for the window, then the word that it is time to draw that."""
        self.serial += 1
        states = [MAXIMIZED, ACTIVATED] if self.expanded else [ACTIVATED]
        body = struct.pack(f"<iiI{len(states)}I", width, height, 4 * len(states), *states)
        return struct.pack("<IHH", self.top, 0, 8 + len(body)) + body + struct.pack("<IHHI", self.surface, 0, 12, self.serial)

    def from_desk(self, who, opcode, message):
        if who == 1 and opcode == 1:  # This number is free again.
            self.kinds.pop(struct.unpack_from("<I", message, 8)[0], None)
        if self.desk.bare and self.kinds.get(who) == "wl_registry" and opcode == 0 and b"zxdg_decoration_manager" in message:
            return b"", b""
        # What the real desktop says about the window keeps the state that it does not know of.
        if self.kinds.get(who) == "xdg_toplevel" and opcode == 0 and self.expanded:
            length = struct.unpack_from("<I", message, 16)[0]
            body = struct.pack("<iiI", *self.desk.display.size, length + 4) + message[20:20 + length] + struct.pack("<I", MAXIMIZED)
            return struct.pack("<IHH", who, 0, 8 + len(body)) + body, b""
        return message, b""
