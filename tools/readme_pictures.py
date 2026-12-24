"""Draws the moving pictures of the README. Letters become shapes, since GitHub shows a drawing without its fonts.

    python3 tools/readme_pictures.py

The numbers in them are measured, and docs/SPEED.md says how."""
import math
import os
import random
import re
import subprocess
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "docs", "pictures")
# Our slowest start, and the fastest of each of the others in the order they arrive. docs/SPEED.md has the runs.
OURS, RIVALS = 73, [("Beekeeper Studio", 1909), ("DbGate", 3735), ("DBeaver", 4364)]
MEMORY = "104 MB", "the others take 615 MB and up"

BODY = "M115 17C122 19 122 27 122 34C123 46 138 53 151 64C170 80 181 100 181 123C181 160 147 182 100 182C53 182 19 160 19 123C19 97 36 76 60 63C80 52 92 43 100 28C105 19 109 15 115 17z"
LOOKS = {
    "dark": dict(bg="#111111", line="#2a2a2a", ink="#f5f5f5", mid="#a6a6a6", dim="#7d7d7d", track="#222222", slow="#5c5c5c"),
    "light": dict(bg="#ffffff", line="#dcdcdc", ink="#141414", mid="#5a5a5a", dim="#767676", track="#ededed", slow="#b4b4b4"),
}
RED = "#f0475a"


def star(blinks=True, asleep=False):
    if asleep:
        return sleeper()

    def fang(x):
        return f"M{x - 4} 140h8q-.5 6.2-4 9.5q-3.5-3.3-4-9.5z"
    eyes = '<g class="blink">' if blinks else "<g>"
    return (f'<path d="{BODY}" fill="{RED}"/><ellipse cx="41" cy="143" rx="11" ry="7" fill="#ff7482"/><ellipse cx="159" cy="143" rx="11" ry="7" fill="#ff7482"/>'
            f'{eyes}<ellipse cx="63" cy="119" rx="15" ry="19" fill="#2a0609"/><ellipse cx="137" cy="119" rx="15" ry="19" fill="#2a0609"/><circle cx="67.2" cy="111.8" r="5.7" fill="#fff"/><circle cx="141.2" cy="111.8" r="5.7" fill="#fff"/></g>'
            f'<path d="{fang(92)}" fill="#fff" stroke="#fff" stroke-width="2.5" stroke-linejoin="round"/><path d="{fang(108)}" fill="#fff" stroke="#fff" stroke-width="2.5" stroke-linejoin="round"/>'
            '<path d="M85 136.5q15 9 30 0" fill="none" stroke="#2a0609" stroke-width="5.2" stroke-linecap="round"/>')


BLINK = ".blink{transform-origin:100px 119px;animation:blink 5.2s infinite}@keyframes blink{0%,93%,100%{transform:scaleY(1)}96%{transform:scaleY(.08)}}"
STILL = "@media (prefers-reduced-motion:reduce){*{animation:none!important}}"


class Letters:
    """Turns text into shapes with the fonts of the app."""

    def __init__(self):
        self.folder = tempfile.TemporaryDirectory()
        conf = os.path.join(self.folder.name, "fonts.conf")
        with open(conf, "w") as f:
            f.write(f'<?xml version="1.0"?><!DOCTYPE fontconfig SYSTEM "fonts.dtd"><fontconfig><dir>{ROOT}/assets/fonts</dir><cachedir>{self.folder.name}/cache</cachedir></fontconfig>')
        self.env = {**os.environ, "FONTCONFIG_FILE": conf}

    def __call__(self, x, y, text, size, fill, weight=500, anchor="start", family="IBM Plex Sans", more=""):
        safe = text.replace("&", "&amp;").replace("<", "&lt;")
        drawing = f'<svg xmlns="http://www.w3.org/2000/svg" width="1600" height="300"><text x="0" y="200" font-family="{family}" font-weight="{weight}" font-size="{size}">{safe}</text></svg>'
        out = subprocess.run(["rsvg-convert", "-f", "svg"], input=drawing, capture_output=True, text=True, env=self.env, check=True).stdout
        shapes, right = [], 0
        for d in re.findall(r'<path [^>]*?d="([^"]*)"', out):
            right = max([right] + [float(n) for n in re.findall(r"-?[\d.]+", d)][::2])
            shapes.append(re.sub(r"\s*([A-Z])\s*", r"\1", re.sub(r"-?\d+\.\d+", lambda n: f"{float(n[0]):.2f}".rstrip("0").rstrip("."), d)))
        assert shapes, text
        left = {"start": x, "middle": x - right / 2, "end": x - right}[anchor]
        return f'<g transform="translate({left:.2f} {y})" fill="{fill}"{more}><path transform="translate(0 -200)" d="{"".join(shapes)}"/></g>'


def save(name, width, height, title, style, body):
    with open(os.path.join(OUT, name), "w") as f:
        f.write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}" width="{width}" height="{height}" role="img" aria-label="{title}"><title>{title}</title><style>{style}{STILL}</style>{body}</svg>\n')


def hero(letters, phone=False):
    """The Count above a city whose windows light up, like the board in the app where every window is an order."""
    w, h, rnd = (720, 860, random.Random(5)) if phone else (1280, 560, random.Random(8))
    out = ['<defs><clipPath id="c"><rect width="W" height="H" rx="20"/></clipPath><radialGradient id="g"><stop offset="0" stop-color="#f0475a" stop-opacity=".42"/><stop offset=".5" stop-color="#f0475a" stop-opacity=".13"/><stop offset="1" stop-color="#f0475a" stop-opacity="0"/></radialGradient><linearGradient id="s" x2="0" y2="1"><stop stop-color="#070918"/><stop offset="1" stop-color="#141a44"/></linearGradient></defs><g clip-path="url(#c)"><rect width="W" height="H" fill="url(#s)"/>'.replace("W", str(w)).replace("H", str(h))]
    for _ in range(90):
        x, y = rnd.uniform(10, w - 10), rnd.uniform(10, h - 180)
        out.append(f'<circle cx="{x:.0f}" cy="{y:.0f}" r="{rnd.choice([.9, 1.2, 1.7])}" fill="#fff" opacity="{rnd.uniform(.35, .95):.2f}"{f""" class="t" style="animation-delay:-{rnd.uniform(0, 4):.1f}s" """ if rnd.random() < .4 else ""}/>')
    out.append(f'<circle cx="{360 if phone else 985}" cy="{195 if phone else 205}" r="{290 if phone else 250}" fill="url(#g)"/>')
    x = -14
    while x < w:
        wide = rnd.choice([74, 88, 102])
        # Low enough to leave the words and the Count alone.
        tall = rnd.randint(5, 11)
        top = h - 26 - tall * 15
        out.append(f'<rect x="{x}" y="{top - 14}" width="{wide}" height="{h - top + 14}" fill="{rnd.choice(["#1b2350", "#1f2859", "#182047"])}"/>')
        if tall < 9 and rnd.random() < .5:
            out.append(f'<rect x="{x + wide // 2 - 1}" y="{top - 44}" width="2" height="30" fill="#1f2859"/>')
        for row in range(tall):
            for col in range((wide - 14) // 14):
                lit = rnd.random() < .2 + .6 * (row / tall)
                colour = RED if lit and rnd.random() < .07 else "#ffd27a" if lit else "#2b3570"
                late = f' class="w" style="animation-delay:{rnd.uniform(.2, 3.4):.1f}s"' if lit else ""
                if lit:
                    out.append(f'<rect x="{x + 9 + col * 14}" y="{top + row * 15}" width="8" height="9" fill="#2b3570"/>')
                out.append(f'<rect x="{x + 9 + col * 14}" y="{top + row * 15}" width="8" height="9" fill="{colour}"{late}/>')
        x += wide + 6
    if phone:
        out.append(f'<g transform="translate(200 40) scale(1.6)"><g class="f">{star()}</g></g>')
        out.append(letters(360, 480, "BloodQL", 124, "#fff", 600, "middle"))
        out.append(letters(360, 548, "The fastest open source database GUI", 36, "#fff", 500, "middle"))
        out.append(letters(360, 600, "PostgreSQL, MySQL, SQLite and ClickHouse", 28, "#b9c0ea", 400, "middle"))
    else:
        out.append(f'<g transform="translate(842 52) scale(1.45)"><g class="f">{star()}</g></g>')
        out.append(letters(76, 178, "BloodQL", 118, "#fff", 600))
        out.append(letters(80, 246, "The fastest open source database GUI", 36, "#fff"))
        out.append(letters(80, 296, "PostgreSQL, MySQL, SQLite and ClickHouse", 23, "#b9c0ea", 400))
    out.append("</g>")
    save("hero-phone.svg" if phone else "hero.svg", w, h, "BloodQL, the fastest open source database GUI", BLINK + ".f{animation:f 6s ease-in-out infinite}@keyframes f{50%{transform:translateY(-9px)}}.w{animation:w .5s both}@keyframes w{from{opacity:0}}.t{animation:t 4s infinite}@keyframes t{50%{opacity:.15}}", "".join(out))


def race(letters, look, phone=False):
    """Every bar runs on real time. The others take as long here as they took on the computer they were measured on."""
    first, down = (84, 150) if phone else (78, 106)
    c, w, whole = LOOKS[look], 720 if phone else 1280, 8.0
    h = first + down * len(RIVALS) + (132 if phone else 92)
    left, right = 36 if phone else 48, 684 if phone else 1232
    last = max(t for _, t in RIVALS)
    end = last / 1000 / whole * 100
    fast = OURS / 1000 / whole * 100
    style = (f".a{{animation:a {whole}s linear infinite}}@keyframes a{{0%{{transform:translateX(-30px)}}{fast:.2f}%,97%{{transform:none}}100%{{transform:translateX(-30px)}}}}"
             f".n{{animation:n {whole}s infinite}}@keyframes n{{0%{{opacity:0}}{fast:.2f}%,97%{{opacity:1}}100%{{opacity:0}}}}")
    for i, (_, took) in enumerate(RIVALS, 1):
        there, away = took / 1000 / whole * 100, -(right - left) * took / last
        style += (f".b{i}{{animation:b{i} {whole}s linear infinite}}@keyframes b{i}{{0%{{transform:translateX({away:.1f}px)}}{there:.2f}%,97%{{transform:none}}100%{{transform:translateX({away:.1f}px)}}}}"
                  f".m{i}{{animation:m{i} {whole}s infinite}}@keyframes m{i}{{0%,{there:.2f}%{{opacity:0}}{there + .6:.2f}%,97%{{opacity:1}}100%{{opacity:0}}}}"
                  f".o{i}{{opacity:0;animation:o{i} {whole}s infinite}}@keyframes o{i}{{0%{{opacity:0}}1.5%,{there:.2f}%{{opacity:1}}{there + .6:.2f}%,100%{{opacity:0}}}}")
    # The Count is in the moment we are open. He hops, then falls asleep waiting, and wakes up when the last one arrives.
    nap = end * .52
    style += (f".c{{animation:n {whole}s infinite}}"
              f".up{{animation:up {whole}s infinite}}@keyframes up{{0%,{nap:.2f}%{{opacity:1}}{nap + .3:.2f}%,{end:.2f}%{{opacity:0}}{end + .3:.2f}%,100%{{opacity:1}}}}"
              f".nap{{opacity:0;animation:nap {whole}s infinite}}@keyframes nap{{0%,{nap:.2f}%{{opacity:0}}{nap + .3:.2f}%,{end:.2f}%{{opacity:1}}{end + .3:.2f}%,100%{{opacity:0}}}}"
              f".hop{{animation:hop {whole}s infinite}}@keyframes hop{{0%,{fast:.2f}%{{transform:translateY(0)}}{fast + 3:.2f}%{{transform:translateY(-46px)}}{fast + 6:.2f}%{{transform:none}}{fast + 8:.2f}%{{transform:translateY(-18px)}}{fast + 10:.2f}%,{end:.2f}%{{transform:none}}{end + 2.5:.2f}%{{transform:translateY(-40px)}}{end + 5:.2f}%,100%{{transform:none}}}}"
              ".z{opacity:0;animation:z 1.6s linear infinite}@keyframes z{0%{opacity:0;transform:translate(0,14px)}40%{opacity:1}100%{opacity:0;transform:translate(16px,-26px)}}")
    body = [f'<rect x="1" y="1" width="{w - 2}" height="{h - 2}" rx="18" fill="{c["bg"]}" stroke="{c["line"]}" stroke-width="2"/>']
    big, small, value = (34, 27, 56) if phone else (30, 21, 46)
    thick = 26 if phone else 20
    for i, (name, took) in enumerate([("BloodQL", OURS), *RIVALS]):
        at, which = first + down * i, "fastest open" if i else "slowest open"
        body.append(letters(left, at, name, big, c["ink"], 600))
        body.append(letters(left, at + 38, which, small, c["mid"], 400) if phone else letters(left + 27 + 15.9 * len(name), at, which, small, c["mid"], 400))
        bar, long = at + (62 if phone else 26), max(26 if phone else 20, (right - left) * took / last)
        body.append(f'<clipPath id="k{i}"><rect x="{left}" y="{bar}" width="{right - left}" height="{thick}" rx="{thick / 2}"/></clipPath>'
                    f'<rect x="{left}" y="{bar}" width="{right - left}" height="{thick}" rx="{thick / 2}" fill="{c["track"]}"/>')
        if i:
            body.append(letters(right, at + 6, f"{took:,} ms", value, c["ink"], 600, "end", more=f' class="m{i}"'))
            body.append(letters(right, at, "still opening", small + 3, c["mid"], 400, "end", more=f' class="o{i}"'))
            body.append(f'<g clip-path="url(#k{i})"><rect class="b{i}" x="{left}" y="{bar}" width="{long:.1f}" height="{thick}" rx="{thick / 2}" fill="{c["slow"]}"/></g>')
        else:
            body.append(letters(right, at + 6, f"{OURS} ms", value, RED, 600, "end", more=' class="n"'))
            tall = 84 if phone else 62
            size = tall / 172
            body.append(f'<g transform="translate({(330 if phone else 880)} {bar - 182 * size:.1f}) scale({size:.3f})"><g class="c"><g class="hop"><g class="up">{star()}</g><g class="nap">{sleeper()}<g class="z">'
                        f'<path d="M168 40h26l-26 32h26" fill="none" stroke="{c["mid"]}" stroke-width="9" stroke-linecap="round" stroke-linejoin="round"/></g></g></g></g></g>')
            body.append(f'<g clip-path="url(#k{i})"><rect class="a" x="{left}" y="{bar}" width="{long:.1f}" height="{thick}" rx="{thick / 2}" fill="{RED}"/></g>')
    others = ", ".join(f"{name} in {took:,} ms" for name, took in RIVALS)
    save(f"race-{look}{'-phone' if phone else ''}.svg", w, h, f"BloodQL opens in {OURS} ms at its slowest, {others} at the fastest", BLINK + style, "".join(body))


def numbers(letters, look, phone=False):
    c, air = LOOKS[look], 0
    cards = [("0", "dropped frames", "scrolling a million rows"), (MEMORY[0], "of memory", MEMORY[1]), ("$0", "for every feature", "and for your whole team")]
    body = []
    if phone:
        w, h = 720, 3 * 170 + 2 * 16 + air
        for i, (big, first, second) in enumerate(cards):
            y = air + i * 186
            body.append(f'<rect x="1" y="{y + 1}" width="718" height="168" rx="18" fill="{c["bg"]}" stroke="{c["line"]}" stroke-width="2"/>')
            body.append(letters(36, y + 114, big, 84, RED if i == 0 else c["ink"], 600))
            body.append(letters(346, y + 78, first, 32, c["ink"]))
            body.append(letters(346, y + 120, second, 28, c["mid"], 400))
    else:
        w, h, wide = 1280, 236 + air, (1280 - 2 * 20) / 3
        for i, (big, first, second) in enumerate(cards):
            x = i * (wide + 20)
            body.append(f'<rect x="{x + 1:.1f}" y="{air + 1}" width="{wide - 2:.1f}" height="234" rx="18" fill="{c["bg"]}" stroke="{c["line"]}" stroke-width="2"/>')
            body.append(letters(x + 34, air + 106, big, 82, RED if i == 0 else c["ink"], 600))
            body.append(letters(x + 36, air + 160, first, 25, c["ink"]))
            body.append(letters(x + 36, air + 194, second, 22, c["mid"], 400))
    save(f"numbers-{look}{'-phone' if phone else ''}.svg", w, h, f"0 dropped frames scrolling a million rows, {MEMORY[0]} of memory where {MEMORY[1]}, $0 for every feature", "", "".join(body))


MARKS = {
    "macos": '<path transform="translate(24 15) scale(1.08)" d="M18.7 14.9c0-3.2 2.6-4.7 2.7-4.8-1.5-2.2-3.8-2.5-4.6-2.5-2-.2-3.8 1.1-4.8 1.1s-2.5-1.1-4.1-1.1c-2.1 0-4.1 1.2-5.200 3.100-2.200 3.900-.600 9.600 1.600 12.700 1.100 1.500 2.300 3.200 4 3.200 1.600-.1 2.200-1 4.100-1s2.500 1 4.200 1 2.800-1.600 3.900-3.100c1.200-1.800 1.700-3.500 1.700-3.600-.1 0-3.500-1.300-3.500-5zM15.500 5.500c.9-1 1.500-2.500 1.300-4-1.300.1-2.800.9-3.700 1.900-.8.9-1.500 2.400-1.300 3.800 1.400.1 2.800-.7 3.700-1.700z"/>',
    "linux": '<path transform="translate(23 17)" fill="none" stroke-width="2.6" stroke-linecap="round" stroke-linejoin="round" d="M2 2h24v20H2zM7.500 8l4 4-4 4M14.500 16h6"/>',
}


def take(letters, system, look):
    """A button of the top. The dark one is for a dark page, so it is light."""
    ink, bg = ("#141414", "#f5f5f5") if look == "dark" else ("#ffffff", "#141414")
    name = {"macos": "Download for macOS", "linux": "Download for Linux"}[system]
    mark = MARKS[system].replace("<path ", f'<path {"stroke" if system == "linux" else "fill"}="{ink}" ', 1)
    save(f"take-{system}-{look}.svg", 284, 62, name, "", f'<rect width="284" height="62" rx="11" fill="{bg}"/>{mark}' + letters(64, 38.5, name, 21, ink))


def sleeper():
    def fang(x):
        return f"M{x - 3.5} 141.5h7q-.5 6.2-3.5 9.5q-3-3.3-3.5-9.5z"
    return (f'<path d="{BODY}" fill="{RED}"/><ellipse cx="41" cy="143" rx="11" ry="7" fill="#ff7482"/><ellipse cx="159" cy="143" rx="11" ry="7" fill="#ff7482"/>'
            '<path d="M50 119Q63 130 76 119M124 119Q137 130 150 119" fill="none" stroke="#2a0609" stroke-width="7" stroke-linecap="round"/>'
            f'<path d="{fang(94)}{fang(106)}" fill="#fff" stroke="#fff" stroke-width="2.5" stroke-linejoin="round"/>'
            '<path d="M90 139q10 5 20 0" fill="none" stroke="#2a0609" stroke-width="5.2" stroke-linecap="round"/>')


def count():
    """The Count, asleep after a day of counting."""
    body = f'<g class="b">{sleeper()}</g>'
    save("count.svg", 200, 196, "Count Starcula, asleep", ".b{transform-origin:100px 184px;animation:b 4.5s ease-in-out infinite}@keyframes b{50%{transform:scale(1.025,.965)}}", body)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    pen = Letters()
    count()
    for phone in (False, True):
        hero(pen, phone)
    for one in LOOKS:
        for phone in (False, True):
            race(pen, one, phone)
            numbers(pen, one, phone)
        for system in MARKS:
            take(pen, system, one)
    for name in sorted(os.listdir(OUT)):
        print(f"{os.path.getsize(os.path.join(OUT, name)) // 1000:>5} KB  {name}")
