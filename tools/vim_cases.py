#!/usr/bin/env python3
"""Asks Neovim what it does with many short lists of keys, and keeps the answers in tests/vim/cases.tsv."""
import json, os, random, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SQL = "select id, name\n  from orders o\n where total > 100\n   and (status = 'paid' or note = \"x y\")\n\n-- the rest\nupdate t set a_b = a_b + 1;\n\n\nfoo   bar.baz(qux, [1, 2], {a: b})  \nlast_line here"
SHORT = "one two three\n  four five\nsix"
WORDS = "a.b-c  d_e fg\n\n  x == y; z\n    \n(a (b c) d) 'q' é日 ü"
NUMBERS = "a 7 b -12 c 099\nx1 = 5\n  0"
TEXTS = [SQL, SHORT, WORDS, NUMBERS]

HAND = []


def add(text, at, *keys):
    for k in keys:
        HAND.append((text, at, k))


# Moving, and every operator with the motion.
MOTIONS = ["h", "l", "j", "k", "0", "^", "$", "w", "W", "b", "B", "e", "E", "ge", "gE", "gg", "G", "2G", "3w", "2b", "2e", "f ", "Fo", "to", "Te", "2fa", "fa;", "fa,", "ta;", "}", "{", "2}", "%", "g_", "3|", "+", "-", "_", "2_", "*", "#", "/a<CR>", "?a<CR>", "/a<CR>n", "/a<CR>N", "n", " ", "<BS>", "2j", "9l", "<CR>"]
for spot in [(1, 0), (1, 8), (2, 4), (4, 9), (7, 4), (10, 7), (11, 3)]:
    add(SQL, spot, *MOTIONS)
for spot in [(1, 0), (1, 7), (2, 3), (4, 8), (7, 9), (10, 3)]:
    add(SQL, spot, *["d" + m for m in MOTIONS if m not in "n"], *["c" + m + "X<Esc>" for m in MOTIONS if m not in "n"], *["y" + m + "P" for m in MOTIONS if m not in "n"])
for spot in [(1, 0), (1, 4), (3, 2), (5, 3), (5, 13)]:
    add(WORDS, spot, "w", "dw", "cwX<Esc>", "b", "db", "e", "de", "ge", "W", "dW", "d2w", "diw", "daw", "ciwX<Esc>", "2dw", "~", "3~", "g~iw", "gUiw", "x", "3x", "X", "rz", "3rz", "s!<Esc>", "D", "C!<Esc>", "yyp", "J", "di(", "da(", "di'", "ya)P")
# Objects.
for spot in [(4, 9), (4, 25), (4, 33), (10, 14), (10, 21), (10, 30), (1, 6), (2, 0), (5, 0), (8, 0), (11, 9)]:
    add(SQL, spot, *["d" + o for o in ["iw", "aw", "iW", "aW", "i(", "a(", "ib", "i[", "a]", "i{", "aB", "i'", "a'", 'i"', 'a"', "ip", "ap", "2iw", "2aw", "3aw", "2ip", "2ap"]], "vip<Esc>", "viwd", "vawd", "viwiwd", "vapd", "vi(d", "va(d", "vi'cX<Esc>")
# Lines.
for spot in [(1, 0), (2, 5), (4, 2), (5, 0), (11, 2)]:
    add(SQL, spot, "dd", "3dd", "d2d", "2d2d", "yyp", "yyP", "2yyjp", "yj", "yk", "yjp", "dj", "dk", "d2j", "ccX<Esc>", "2ccX<Esc>", "SX<Esc>", "ddp", "ddP", "dd3p", "dG", "dgg", "yGp", "ygg", ">>", "<<", "3>>", ">j", "<k", ">ip", "J", "3J", "gJ", "guu", "gUU", "g~~", "gUj", "gcc", "gcj", "gcip", "gccgcc", "ox<Esc>", "Ox<Esc>", "3ox<Esc>", "o<Esc>", "O<Esc>", "ox<CR>y<Esc>", "o<CR>y<Esc>", "Ax<CR>y<Esc>", "I-<Esc>", "gI-<Esc>", "3ix<Esc>", "3Ax<Esc>", "ix<Esc>i<Esc>", "Rabc<Esc>", "Rabc<BS><BS><Esc>", "2Rab<Esc>", "ix<BS>y<Esc>", "i<C-w><Esc>", "Aab cd<C-w><Esc>", "Aab<C-u><Esc>", "i<Tab>x<Esc>", "yyVp", "yiwVp", "r<CR>")
# Registers, repeats, undo and macros.
add(SQL, (1, 0), '"ayw"byyj"ap"bp', '"ayw"Ayw$"ap', '"ayy"Ayyj"ap', "dwdwdw\"1p", "dwjdw\"-p", "ddjddjdd\"1p\"2p\"3p", 'yiwjdw"0P', '"_dwP', "ywdw\"0P", "xp", "xxxp", "ddu", "ddjddu", "dduu<C-r>", "ddjdduu", "ddjdduu<C-r>", "ddjdduu2<C-r>", "ix<Esc>u", "ixyz<Esc>jiq<Esc>uu", "cwab<Esc>w.", "dw..", "dwj.", "2dw.", "dw3.", "ddj.", "Ax<Esc>j.", "ox<Esc>.", "ox<Esc>3.", "ia<Esc>3.", "xj.", "3xj.", "rxl.", ">>j.", "Jj.", "~.", "gUiww.", "dfe.", "ct x<Esc>w.", "cwab<Esc>jw.u", "qaA;<Esc>jq2@a", "qqdwq@q@@", "qa0f d$jq3@a", "ma3jd'a", "ma2jw d`a", "majl`a", "3jmajmb'a", "Gmagg'a", "G<C-o>", "Gggw<C-o>", "G<C-o><C-i>", "3GG''", "G``", "*jcwx<Esc>", "yiwjvep", "yiwjveP", "yiwjvepjvep", "yyjvep", "yyp3.", "wvlly$p", "gUU.", "ix<Left>y<Esc>", "ix<Left>y<Esc>u", "aé<Esc>x", "Ox<Esc>j.", "cwx<Esc>u.", "i<C-r>\"<Esc>", "yiwo<C-r>\"<Esc>", "3dwu", "vjdu", "x5u", "gvd", "vee<Esc>gvd", "vee<Esc>jgvd", "vj<Esc>`<", "vj<Esc>`>", "ylvey$P")
# Selecting.
for spot in [(1, 0), (1, 8), (2, 4), (4, 9), (10, 9)]:
    add(SQL, spot, "vd", "vld", "v$d", "vjd", "vwd", "vey$p", "vjy", "vjcX<Esc>", "vex", "vesX<Esc>", "vjJ", "vjgJ", "veu", "veU", "ve~", "verx", "vjrx", "vj>", "vj<", "vj2>", "Vd", "Vjd", "VjyP", "VjcX<Esc>", "VU", "Vjrx", "V>", "VjJ", "Vp", "vjX", "vjD", "vjY", "vjC!<Esc>", "voed", "vjohd", "vjVd", "Vvd", "vv", "VV", "veIx<Esc>", "veAx<Esc>", "ve<Esc>x", "vjd.", "vld.", "Vjd.", "vlcX<Esc>w.", "vjgc", "vip>", "v3jd", "vG", "vggd", "v}d", "v/a<CR>d", "vfad", "vj$d", "vjgUgv~",
        "<C-v>d", "<C-v>jd", "<C-v>jld", "<C-v>2jly$p", "<C-v>2jlyP", "<C-v>jlcX<Esc>", "<C-v>2jIX<Esc>", "<C-v>2jAX<Esc>", "<C-v>2jlAX<Esc>", "<C-v>j$AX<Esc>", "<C-v>2j$d", "<C-v>2jlrx", "<C-v>2jlU", "<C-v>2jl~", "<C-v>jlD", "<C-v>jlO<Esc>", "<C-v>2jllohd", "<C-v>jlcX<Esc>u", "<C-v>2jIX<Esc>u", "<C-v>jld.", "<C-v>2jlyjp", "<C-v>jlyGp", "<C-v>jC!<Esc>", "<C-v>jIXYZ<Esc>", "<C-v>jlAXYZ<Esc>", "<C-v>jlcXYZ<Esc>", "v$y$p", "v$hd", "vlld", "va\"d", "vibd")
# Numbers.
for spot in [(1, 0), (1, 3), (1, 8), (1, 12), (2, 0), (3, 0), (3, 2)]:
    add(NUMBERS, spot, "<C-a>", "<C-x>", "5<C-a>", "20<C-x>", "<C-a>.", "3<C-a>..")
# The command line.
for spot in [(1, 0), (4, 5), (11, 3)]:
    add(SQL, spot, *[":" + c + "<CR>" for c in ["3", "$", ".+2", "2d", "2,4d", ".,.+1d", "%d", "$d", "2y|", "s/a/X/", "s/a/X/g", "%s/a/X/g", "%s/a/X/", "%s/\\w\\+/<&>/", "%s/\\(\\w\\+\\) \\(\\w\\+\\)/\\2 \\1/", "%s/o\\w*/\\U&/g", "%s/o\\w*/\\u&/g", "2,3s/ //g", "%s/$/;/", "%s/^/> /", "%s/,\\s*/,\\r/g", "%s/nothing/x/e", "g/a/d", "v/a/d", "g!/a/d", "g/a/s/a/X/g", "g/or/normal Ax", "%normal Ax", "2,3normal! dw", "2m$", "2m0", "1,2m4", "4m1", "2t.", "2t0", "1,2t$", "2,3>", "2,3<", "2,3j", "%j", "%sort", "%sort!", "%sort u", "2,4sort n", "g/^$/d", "%s/\\s\\+$//", "/from/", "/from/+1d", "%s/A/z/gi", "%s/\\<id\\>/ID/", "%s/a_b/&&/g", "%s#a#/#g", "k a", "g/a/m0", "%s/\\d\\+/0/g", "%s/x*/-/g"]], ":s/a/X/<CR>j&", "jj:s/a/X/<CR>u", ":%s/a/X/g<CR>u", "Vj:s/a/X/g<CR>", "vj:d<CR>", ":2,3d<CR>u", ":g/a/d<CR>u", "2:d<CR>", ":%s/a/X/g<CR><C-r>", "d/t<CR>", "d?e<CR>", "c/t<CR>X<Esc>n.", "y/t<CR>P", "d/t<CR>.")


def loose(n, seed=7):
    """Commands put together by chance."""
    r = random.Random(seed)
    moves = ["h", "l", "j", "k", "w", "b", "e", "0", "$", "^", "W", "B", "E", "ge", "G", "gg", "}", "{", "f ", "te", "Fa", "%", "2w", "3l", "2j", "+", "-", ";", ","]
    objects = ["iw", "aw", "iW", "aW", "ip", "ap", "i(", "a(", "i'", 'a"']
    ops = ["d", "c", "y", "gu", "gU", "g~", ">", "<"]
    simple = ["x", "X", "p", "P", "J", "~", "D", "dd", "yy", ">>", "<<", "u", "<C-r>", ".", "gJ", "Y", "rk", "3x", "2dd", "cchi<Esc>", "A.<Esc>", "I#<Esc>", "onew<Esc>", "Oup<Esc>", "sab<Esc>", "Czz<Esc>", "i()<Esc>", "a, <Esc>", "3p", "gp", "gP", "mx", "`x", "'x", "2."]
    seen = ["d", "y", "c!<Esc>", "x", "U", "~", "p", ">", "J", "<Esc>", "rq", "o<Esc>"]
    out = []
    for _ in range(n):
        keys = ""
        for _ in range(r.randint(2, 7)):
            k = r.random()
            if k < .3: keys += r.choice(moves)
            elif k < .55:
                op = r.choice(ops)
                # Neovim turns the whole line around when these have nowhere to go.
                stuck = op[0] == "g"
                keys += op + r.choice([m for m in moves + objects if not (stuck and m in ("h", "0", "^", "gg", "{", "b", "B"))]) + ("new<Esc>" if op == "c" else "")
            elif k < .85: keys += r.choice(simple)
            else: keys += r.choice(["v", "V", "<C-v>"]) + "".join(r.choice(moves[:12]) for _ in range(r.randint(0, 2))) + r.choice(seen)
        text = r.choice(TEXTS)
        lines = text.split("\n")
        line = r.randint(1, len(lines))
        out.append((text, (line, r.randint(0, max(0, len(lines[line - 1]) - 1))), keys))
    return out


LUA = """
vim.o.shiftwidth = 2 vim.o.softtabstop = 2 vim.o.expandtab = true vim.o.swapfile = false vim.o.undofile = false
vim.o.lines = 40 vim.o.report = 9999 vim.o.more = false vim.o.shortmess = 'aoOTIcFsWA'
local cases = vim.json.decode(table.concat(vim.fn.readfile(IN), "\\n"))
local out, slow = {}, {}
for i, c in ipairs(cases) do
  local began = vim.uv.hrtime()
  vim.cmd('silent! enew!')
  vim.bo.commentstring = '-- %s'
  vim.bo.undolevels = -1
  vim.api.nvim_buf_set_lines(0, 0, -1, false, vim.split(c[1], "\\n", {plain = true}))
  vim.bo.undolevels = 1000
  for r in ('"0123456789-abcxyz/'):gmatch('.') do pcall(vim.fn.setreg, r, {}) end
  vim.fn.setreg('/', '[a-z]') vim.fn.setreg('"', 'REG')
  -- Nothing of the case before may show, so each one starts with a search and a change of its own.
  vim.fn.setreg('"', 'REG')
  vim.cmd('silent! delmarks! | delmarks A-Z0-9 | clearjumps')
  vim.api.nvim_feedkeys(vim.api.nvim_replace_termcodes('Gix<Esc>ugg0mxix<Esc>ufa', true, true, true), 'tx', false)
  vim.fn.setreg('"', 'REG')
  vim.fn.cursor(c[2][1], vim.fn.byteidx(vim.fn.getline(c[2][1]), c[2][2]) + 1)
  pcall(vim.api.nvim_feedkeys, vim.api.nvim_replace_termcodes(c[3], true, true, true), 'tx', false)
  local mode = vim.fn.mode()
  local text = table.concat(vim.api.nvim_buf_get_lines(0, 0, -1, false), "\\n")
  local p = vim.fn.getcharpos('.')
  out[i] = {text, p[2], p[3] - 1, mode, vim.fn.getreg('"'), vim.fn.getregtype('"'):sub(1, 1)}
  vim.api.nvim_feedkeys(vim.api.nvim_replace_termcodes('<Esc>', true, true, true), 'tx', false)
  if vim.uv.hrtime() - began > 1e8 then slow[#slow + 1] = c[3] end
end
if #slow > 0 then vim.fn.writefile(slow, '/tmp/claude-1000/s/282275305352/scratchpad/slow', 'a') end
vim.fn.writefile({vim.json.encode(out)}, OUT)
vim.cmd('qa!')
"""


def ask(cases):
    # Several at once, since they do not depend on each other.
    parts = [cases[i::16] for i in range(16)]
    with tempfile.TemporaryDirectory() as folder:
        running = []
        for i, some in enumerate(parts):
            a, b, s = (os.path.join(folder, f"{i}.{n}") for n in ("in", "out", "lua"))
            open(a, "w").write(json.dumps(some))
            open(s, "w").write(f"local IN, OUT = {json.dumps(a)}, {json.dumps(b)}\n" + LUA)
            running.append((b, subprocess.Popen(["nvim", "-u", "NONE", "-i", "NONE", "--headless", "-n", "-c", f"luafile {s}"], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)))
        out = [None] * len(cases)
        for i, (b, p) in enumerate(running):
            _, err = p.communicate(timeout=100)
            if not os.path.exists(b):
                sys.exit(f"Neovim stopped. {err.decode()[-600:]}")
            for k, one in enumerate(json.load(open(b))):
                out[i + k * 16] = one
    return out


def safe(text):
    return text.replace("\\", "\\\\").replace("\n", "\\n").replace("\t", "\\t")


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 1500
    seed = int(sys.argv[2]) if len(sys.argv) > 2 else 7
    to = sys.argv[3] if len(sys.argv) > 3 else os.path.join(ROOT, "tests", "vim", "cases.tsv")
    cases = list(dict.fromkeys(HAND)) + loose(n, seed) if len(sys.argv) < 4 else loose(n, seed)
    texts = list(dict.fromkeys(c[0] for c in cases))
    with open(to, "w") as f:
        for text in texts:
            f.write("text\t" + safe(text) + "\n")
        for (text, at, keys), (after, line, col, mode, reg, kind) in zip(cases, ask(cases)):
            f.write("\t".join([str(texts.index(text)), str(at[0]), str(at[1]), safe(keys), "=" if after == text else safe(after), str(line), str(col), mode.replace("\x16", "^V"), safe(reg)]) + "\n")
    print(len(cases), "cases in", os.path.relpath(to, ROOT))


main()
