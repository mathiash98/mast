# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only

# order.py FUNCTIONS FILE.ll: gives the interpreter's reads and writes of the guest's memory the ordering of x86, which
# iOS's kernel doesn't give a thread. A read isn't passed by anything after it (LDAPR), and a write passes nothing ahead
# of it (STLR), so only a later read can pass a write, as on x86. Those instructions want aligned addresses, and other
# accesses get a barrier. All of them go through cpu/src/memory.rt's peek and poke, whose bodies this puts in.
#
# It also gives the translator what iOS needs, see ios/jit.c: its code is written at another place than it runs at, so
# each store of its goes through there, and so does each word of a template, which may load or store in that order. One
# that goes to a register's address by itself (T::access and T::through) does so only where it still can.
import re
import sys

functions, path = sys.argv[1:]
names = {}
for number, letters in re.findall(r"\((\d+), ((?:\d+ ∷ )+)\[\]\)", open(functions, encoding="utf-8").read()):
    names["".join(chr(int(c)) for c in letters.split(" ∷ ")[:-1])] = number

PEEK = """  switch i64 %a1, label %one [ i64 3, label %eight  i64 2, label %four  i64 1, label %two ]
"""
POKE = PEEK
for name, bits in ("eight", 64), ("four", 32), ("two", 16):
    size = bits // 8
    head = f"""{name}:
  %{name}_at = inttoptr i64 %a0 to ptr
  %{name}_low = and i64 %a0, {size - 1}
  %{name}_is = icmp eq i64 %{name}_low, 0
"""
    wide = f"  %{name}_v = " + ("add i64 %{0}_p, 0".format(name) if bits == 64 else f"zext i{bits} %{name}_p to i64")
    PEEK += head + f"""  br i1 %{name}_is, label %{name}_a, label %{name}_u, !prof !1
{name}_a:
  %{name}_x = load atomic i{bits}, ptr %{name}_at acquire, align {size}
  br label %{name}_e
{name}_u:
  %{name}_y = load i{bits}, ptr %{name}_at, align 1
  fence acquire
  br label %{name}_e
{name}_e:
  %{name}_p = phi i{bits} [ %{name}_x, %{name}_a ], [ %{name}_y, %{name}_u ]
{wide}
  ret i64 %{name}_v
"""
    narrow = "add i64 %a2, 0" if bits == 64 else f"trunc i64 %a2 to i{bits}"
    POKE += head + f"""  %{name}_v = {narrow}
  br i1 %{name}_is, label %{name}_a, label %{name}_u, !prof !1
{name}_a:
  store atomic i{bits} %{name}_v, ptr %{name}_at release, align {size}
  ret i64 0
{name}_u:
  fence release
  store i{bits} %{name}_v, ptr %{name}_at, align 1
  ret i64 0
"""
PEEK += """one:
  %one_at = inttoptr i64 %a0 to ptr
  %one_x = load atomic i8, ptr %one_at acquire, align 1
  %one_v = zext i8 %one_x to i64
  ret i64 %one_v
"""
POKE += """one:
  %one_at = inttoptr i64 %a0 to ptr
  %one_v = trunc i64 %a2 to i8
  store atomic i8 %one_v, ptr %one_at release, align 1
  ret i64 0
"""

# Code::put, of a place and an end.
PUT = """  %code = inttoptr i64 %a0 to ptr
  %at = load i64, ptr %code, align 8
  %last = getelementptr i8, ptr %code, i64 8
  %end = load i64, ptr %last, align 8
  %next = add i64 %at, 4
  store i64 %next, ptr %code, align 8
  %fits = icmp ule i64 %next, %end
  br i1 %fits, label %store, label %done
store:
  call void @mast_ios_code_word(i64 %at, i64 %a1)
  br label %done
done:
  ret i64 0
"""
WORD = "  call void @mast_ios_code_word(i64 %a0, i64 %a1)\n  ret i64 0\n"
QUAD = "  call void @mast_ios_code_quad(i64 %a0, i64 %a1)\n  ret i64 0\n"

text = open(path, encoding="utf-8").read()


def change(name, body):
    global text
    if name not in names:
        sys.exit(f"order.py: {functions} has no {name}")
    start = text.find(f'define internal fastcc i64 @"function_item (callee {names[name]} C.no_args)"')
    first, end = text.find("entry:\n", start), text.find("\n}\n", start)
    if start < 0 or first < 0 or end < first:
        sys.exit(f"order.py: {path} has no {name}")
    text = text[:first] + body(text[first:end + 1]) + text[end + 1:]


def one(pattern, to, body):
    body, n = re.subn(pattern, to, body)
    if not n:
        sys.exit(f"order.py: nothing is like {pattern}")
    return body


for name, body in (("cpu::memory::peek", PEEK), ("cpu::memory::poke", POKE), ("cpu::emit::_::put", PUT), ("cpu::jit::set", QUAD),
                   ("cpu::jit::put_word", WORD), ("cpu::translate::patch", WORD)):
    change(name, lambda old: "entry:\n" + body)
# Its stores of words are to the code or to its own variables, which stay where they are.
change("cpu::translate::_::finish", lambda old: one(r"store i32 (%v\d+), ptr (%v\d+), align 1",
       r"%w\2 = ptrtoint ptr \2 to i64\n  %x\2 = zext i32 \1 to i64\n  call void @mast_ios_code_word(i64 %w\2, i64 %x\2)", old).replace("%w%", "%w").replace("%x%", "%x"))
put = names["cpu::emit::_::put"]
change("cpu::translate::_::put", lambda old: one(rf'(%v\d+) = (call fastcc i64 @"function_item \(callee {put} C\.no_args\)"\(i64 %v\d+, i64 )(%v\d+)',
       r"%ordered = call i64 @mast_ios_order(i64 \3)\n  \1 = \2%ordered", old))
folded = names["cpu::emit::_::folded"] if "cpu::emit::_::folded" in names else names["cpu::emit::folded"]
for name in "access", "through":
    change(f"cpu::translate::_::{name}", lambda old: one(rf'(%v\d+) = (call fastcc i64 @"function_item \(callee {folded} C\.no_args\)"\([^\n]*)',
           r"%first\1 = \2\n  \1 = call i64 @mast_ios_folded(i64 %first\1)", old).replace("%first%", "%first"))
text += "\ndeclare void @mast_ios_code_word(i64, i64)\ndeclare void @mast_ios_code_quad(i64, i64)\ndeclare i64 @mast_ios_order(i64)\ndeclare i64 @mast_ios_folded(i64)\n"
open(path, "w", encoding="utf-8").write(text)
