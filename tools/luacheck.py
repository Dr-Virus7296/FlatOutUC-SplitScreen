#!/usr/bin/env python3
"""Minimal Lua 5.0/5.1 syntax checker (recursive descent over the full statement/expression grammar).
Usage: luacheck.py file [file...]  -> prints OK or the first error with its line."""
import re, sys

KEYWORDS = {"and", "break", "do", "else", "elseif", "end", "false", "for", "function", "if", "in", "local", "nil", "not",
            "or", "repeat", "return", "then", "true", "until", "while"}
SYMS = ["...", "..", "==", "~=", "<=", ">=", "+", "-", "*", "/", "%", "^", "#", "<", ">", "=", "(", ")", "{", "}", "[", "]",
        ";", ":", ",", "."]

class Err(Exception): pass

def tokenize(src):
    toks = []; i = 0; line = 1; n = len(src)
    while i < n:
        c = src[i]
        if c == "\n": line += 1; i += 1; continue
        if c in " \t\r\f\v": i += 1; continue
        if src.startswith("--", i):
            m = re.match(r"--\[(=*)\[", src[i:])
            if m:
                close = "]" + m.group(1) + "]"; j = src.find(close, i + len(m.group(0)))
                if j < 0: raise Err("line %d: unfinished long comment" % line)
                line += src.count("\n", i, j); i = j + len(close); continue
            j = src.find("\n", i); i = n if j < 0 else j; continue
        m = re.match(r"\[(=*)\[", src[i:])
        if m:
            close = "]" + m.group(1) + "]"; j = src.find(close, i + len(m.group(0)))
            if j < 0: raise Err("line %d: unfinished long string" % line)
            toks.append(("str", "", line)); line += src.count("\n", i, j); i = j + len(close); continue
        if c in "\"'":
            j = i + 1
            while j < n and src[j] != c:
                if src[j] == "\\": j += 1
                if j < n and src[j] == "\n": raise Err("line %d: unfinished string" % line)
                j += 1
            if j >= n: raise Err("line %d: unfinished string" % line)
            toks.append(("str", src[i + 1:j], line)); i = j + 1; continue
        m = re.match(r"0[xX][0-9a-fA-F]+|\d+\.?\d*(?:[eE][+-]?\d+)?|\.\d+(?:[eE][+-]?\d+)?", src[i:])
        if m: toks.append(("num", m.group(0), line)); i += len(m.group(0)); continue
        m = re.match(r"[A-Za-z_][A-Za-z0-9_]*", src[i:])
        if m:
            w = m.group(0); toks.append(("kw" if w in KEYWORDS else "name", w, line)); i += len(w); continue
        for s in SYMS:
            if src.startswith(s, i): toks.append(("sym", s, line)); i += len(s); break
        else:
            raise Err("line %d: unexpected character %r" % (line, c))
    toks.append(("eof", "<eof>", line))
    return toks

class P:
    def __init__(s, toks): s.t = toks; s.p = 0
    def peek(s, k=0): return s.t[s.p + k]
    def at(s, v): t = s.peek(); return t[1] == v and t[0] in ("kw", "sym")
    def take(s): t = s.t[s.p]; s.p += 1; return t
    def expect(s, v):
        t = s.take()
        if t[1] != v or t[0] not in ("kw", "sym"): raise Err("line %d: '%s' expected near '%s'" % (t[2], v, t[1]))
    def name(s):
        t = s.take()
        if t[0] != "name": raise Err("line %d: name expected near '%s'" % (t[2], t[1]))
    def block_end(s): return s.peek()[0] == "eof" or s.at("end") or s.at("else") or s.at("elseif") or s.at("until")
    def block(s):
        while not s.block_end():
            if s.at("return"):
                s.take()
                if not s.block_end() and not s.at(";"): s.explist()
                if s.at(";"): s.take()
                if not s.block_end(): raise Err("line %d: 'end' expected after return" % s.peek()[2])
                return
            if s.at("break"):
                s.take()
                if s.at(";"): s.take()
                continue
            s.stat()
            if s.at(";"): s.take()
    def stat(s):
        t = s.peek()
        if s.at("do"): s.take(); s.block(); s.expect("end")
        elif s.at("while"): s.take(); s.expr(); s.expect("do"); s.block(); s.expect("end")
        elif s.at("repeat"): s.take(); s.block(); s.expect("until"); s.expr()
        elif s.at("if"):
            s.take(); s.expr(); s.expect("then"); s.block()
            while s.at("elseif"): s.take(); s.expr(); s.expect("then"); s.block()
            if s.at("else"): s.take(); s.block()
            s.expect("end")
        elif s.at("for"):
            s.take(); s.name()
            if s.at("="):
                s.take(); s.expr(); s.expect(","); s.expr()
                if s.at(","): s.take(); s.expr()
            else:
                while s.at(","): s.take(); s.name()
                s.expect("in"); s.explist()
            s.expect("do"); s.block(); s.expect("end")
        elif s.at("function"):
            s.take(); s.name()
            while s.at("."): s.take(); s.name()
            if s.at(":"): s.take(); s.name()
            s.funcbody()
        elif s.at("local"):
            s.take()
            if s.at("function"): s.take(); s.name(); s.funcbody()
            else:
                s.name()
                while s.at(","): s.take(); s.name()
                if s.at("="): s.take(); s.explist()
        else:
            kind = s.suffixedexp()
            if s.at("=") or s.at(","):
                if kind != "var": raise Err("line %d: cannot assign to this expression" % t[2])
                while s.at(","):
                    s.take()
                    if s.suffixedexp() != "var": raise Err("line %d: cannot assign" % t[2])
                s.expect("="); s.explist()
            elif kind != "call":
                raise Err("line %d: syntax error near '%s'" % (s.peek()[2], s.peek()[1]))
    def funcbody(s):
        s.expect("(")
        if not s.at(")"):
            while True:
                if s.at("..."): s.take(); break
                s.name()
                if not s.at(","): break
                s.take()
        s.expect(")"); s.block(); s.expect("end")
    def primaryexp(s):
        t = s.peek()
        if t[0] == "name": s.take(); return "var"
        if s.at("("): s.take(); s.expr(); s.expect(")"); return "paren"
        raise Err("line %d: unexpected symbol near '%s'" % (t[2], t[1]))
    def suffixedexp(s):
        kind = s.primaryexp()
        while True:
            if s.at("."): s.take(); s.name(); kind = "var"
            elif s.at("["): s.take(); s.expr(); s.expect("]"); kind = "var"
            elif s.at(":"): s.take(); s.name(); s.args(); kind = "call"
            elif s.at("(") or s.at("{") or s.peek()[0] == "str": s.args(); kind = "call"
            else: return kind
    def args(s):
        if s.peek()[0] == "str": s.take(); return
        if s.at("{"): s.table(); return
        s.expect("(")
        if not s.at(")"): s.explist()
        s.expect(")")
    def table(s):
        s.expect("{")
        while not s.at("}"):
            if s.at("["): s.take(); s.expr(); s.expect("]"); s.expect("="); s.expr()
            elif s.peek()[0] == "name" and s.peek(1)[1] == "=" and s.peek(1)[0] == "sym": s.take(); s.take(); s.expr()
            else: s.expr()
            if s.at(",") or s.at(";"): s.take()
            elif not s.at("}"): raise Err("line %d: '}' expected near '%s'" % (s.peek()[2], s.peek()[1]))
        s.expect("}")
    def simpleexp(s):
        t = s.peek()
        if t[0] in ("num", "str"): s.take(); return
        if s.at("nil") or s.at("true") or s.at("false") or s.at("..."): s.take(); return
        if s.at("{"): s.table(); return
        if s.at("function"): s.take(); s.funcbody(); return
        s.suffixedexp()
    BIN = {"or", "and", "<", ">", "<=", ">=", "~=", "==", "..", "+", "-", "*", "/", "%", "^"}
    def expr(s):
        if s.at("not") or s.at("-") or s.at("#"): s.take(); s.expr(); return
        s.simpleexp()
        while s.peek()[1] in s.BIN and s.peek()[0] in ("kw", "sym"):
            s.take()
            if s.at("not") or s.at("-") or s.at("#"): s.take()
            s.simpleexp()
    def explist(s):
        s.expr()
        while s.at(","): s.take(); s.expr()

def check(src):
    p = P(tokenize(src)); p.block()
    if p.peek()[0] != "eof": raise Err("line %d: '<eof>' expected near '%s'" % (p.peek()[2], p.peek()[1]))

if __name__ == "__main__":
    bad = 0
    for f in sys.argv[1:]:
        try:
            check(open(f, encoding="latin-1").read()); print("OK  ", f)
        except Err as e:
            print("FAIL", f, e); bad += 1
    sys.exit(1 if bad else 0)
