// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// cabinet.dll's FCI: cabinets that this makes, one with all and a set of small ones, stored and packed, are unpacked by FDI again and have
// every byte. run.sh has the Mac's bsdtar look at the first as well.
#include <windows.h>
#include <fci.h>
#include <fdi.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed, blocks, folders, cabinets, placed, continued, asked;
#define CHECK(x) do { if (!(x)) { failed++; printf("line %d: %s\n", __LINE__, #x); } } while (0)
static char mine[] = "mine", where[MAX_PATH];

// What the files have: nothing, a word, text that packs well, noise that doesn't, exactly a block, and one of many blocks.
static const struct { const char *name; unsigned size, kind; } files[] = { { "empty.txt", 0, 0 }, { "word.txt", 5, 0 }, { "sub\\text.txt", 150000, 0 }, { "noise.bin", 100001, 1 },
  { "block.bin", 32768, 1 }, { "mixed.bin", 400000, 2 }, { "end.txt", 0, 0 } };
#define FILES (sizeof files / sizeof *files)
static unsigned char byte_of(unsigned kind, unsigned i) {
  unsigned r = i * 2654435761u; r ^= r >> 15; r *= 2246822519u; r ^= r >> 13;
  return kind == 1 || (kind == 2 && i / 5000 % 3 == 0) ? (unsigned char)r : "The quick brown fox jumps over the lazy dog.\r\n"[(i + i / 997) % 46];
}

static FNFCIALLOC(take) { return malloc(cb); }
static FNFCIFREE(give) { free(memory); }
static FNFCIOPEN(open_it) { CHECK(pv == mine); int f = _open(pszFile, oflag, pmode); if (f < 0) *err = 77; return f; }
static FNFCIREAD(read_it) { return _read((int)hf, memory, cb); }
static FNFCIWRITE(write_it) { return _write((int)hf, memory, cb); }
static FNFCICLOSE(close_it) { return _close((int)hf); }
static FNFCISEEK(seek_it) { return _lseek((int)hf, dist, seektype); }
static FNFCIDELETE(delete_it) { return remove(pszFile); }
static FNFCIGETTEMPFILE(temporary) { return GetTempFileNameA(".", "cab", 0, pszTempName) != 0; }
static FNFCIFILEPLACED(told_file) { placed++; if (fContinuation) continued++; CHECK(cbFile >= 0 && *pszFile && *pccab->szCab); return 0; }
static FNFCISTATUS(told) {
  CHECK(pv == mine);
  if (typeStatus == statusFile) { blocks++; CHECK(cb1 > 0 && cb2 > 0 && cb2 <= 32768 && cb1 <= 32768 + 12); }
  if (typeStatus == statusFolder) folders++;
  if (typeStatus == statusCabinet) { cabinets++; return cb2; }
  return 0;
}
static FNFCIGETNEXTCABINET(next) { asked++; snprintf(pccab->szCab, sizeof pccab->szCab, "set%d.cab", pccab->iCab); return TRUE; }
static FNFCIGETNEXTCABINET(no_next) { return FALSE; }
static FNFCIGETOPENINFO(info) {
  int f = _open(pszName, _O_RDONLY | _O_BINARY);
  if (f < 0) { *err = 42; return -1; }
  *pdate = 0x5D9A; *ptime = 0x6B2F; *pattribs = 0x20;
  return f;
}

static void *__cdecl take2(ULONG n) { return malloc(n); }
static void __cdecl give2(void *p) { free(p); }
static INT_PTR __cdecl open2(char *n, int flags, int mode) { return _open(n, flags, mode); }
static UINT __cdecl read2(INT_PTR f, void *p, UINT n) { return _read((int)f, p, n); }
static UINT __cdecl write2(INT_PTR f, void *p, UINT n) { return _write((int)f, p, n); }
static int __cdecl close2(INT_PTR f) { return _close((int)f); }
static long __cdecl seek2(INT_PTR f, long to, int how) { return _lseek((int)f, to, how); }
static int got, good;
static INT_PTR __cdecl unpacked(FDINOTIFICATIONTYPE kind, PFDINOTIFICATION n) {
  static int now;
  if (kind == fdintCOPY_FILE) {
    for (now = 0; now < (int)FILES && strcmp(files[now].name, n->psz1); now++) {}
    CHECK(now < (int)FILES && n->cb == (long)files[now].size && n->date == 0x5D9A && n->time == 0x6B2F);
    CHECK(n->attribs == (now == 1 ? 0x60 : 0x20));
    got++;
    return _open("out.tmp", _O_BINARY | _O_CREAT | _O_RDWR | _O_TRUNC, 0600);
  }
  if (kind == fdintCLOSE_FILE_INFO) {
    _lseek((int)n->hf, 0, SEEK_SET);
    unsigned char *p = malloc(files[now].size + 1);
    int same = _read((int)n->hf, p, files[now].size + 1) == (int)files[now].size;
    for (unsigned i = 0; same && i < files[now].size; i++) same = p[i] == byte_of(files[now].kind, i);
    if (same) good++; else printf("  %s has other bytes\n", files[now].name);
    free(p);
    _close((int)n->hf);
    return TRUE;
  }
  return 0;
}

static void set(const char *what, const char *name, ULONG size, ULONG folder, TCOMP kind, int reserve, int each) {
  ERF e = { 9, 9, 9 };
  CCAB c = { .cb = size, .cbFolderThresh = folder, .iCab = 1, .setID = 1234, .cbReserveCFHeader = reserve ? 20 : 0, .cbReserveCFFolder = reserve ? 4 : 0, .cbReserveCFData = reserve ? 6 : 0 };
  strcpy(c.szCab, name); strcpy(c.szDisk, "disk"); strcpy(c.szCabPath, where);
  blocks = folders = cabinets = placed = continued = asked = 0;
  HFCI h = FCICreate(&e, told_file, take, give, open_it, read_it, write_it, close_it, seek_it, delete_it, temporary, &c, mine);
  CHECK(h && !e.fError && !e.erfOper);
  for (int i = 0; i < (int)FILES; i++) {
    CHECK(FCIAddFile(h, (char *)(strrchr(files[i].name, '\\') ? strrchr(files[i].name, '\\') + 1 : files[i].name), (char *)files[i].name, i == 1, next, told, info, kind));
    if (each) CHECK(FCIFlushFolder(h, next, told));
  }
  CHECK(FCIFlushCabinet(h, FALSE, next, told));
  CHECK(!e.fError);
  CHECK(FCIDestroy(h));
  ERF e2 = { 0 };
  HFDI d = FDICreate(take2, give2, open2, read2, write2, close2, seek2, cpuUNKNOWN, &e2);
  got = good = 0;
  char one[32];
  for (int i = 1; i <= cabinets; i++) {
    if (i == 1) strcpy(one, name); else snprintf(one, sizeof one, "set%d.cab", i);
    int f = _open(one, _O_RDONLY | _O_BINARY); long length = _lseek(f, 0, SEEK_END); _lseek(f, 0, SEEK_SET);
    FDICABINETINFO about;
    CHECK(FDIIsCabinet(d, f, &about) && about.cbCabinet == length && about.setID == 1234 && about.iCabinet == i - 1 && about.fReserve == !!reserve && about.hasprev == (i > 1) && about.hasnext == (i < cabinets));
    CHECK(!size || length <= (long)size);
    _close(f);
    if (!FDICopy(d, one, where, 0, unpacked, NULL, NULL)) { failed++; printf("  %s: error %d\n", one, e2.erfOper); }
  }
  FDIDestroy(d);
  printf("%s: %s, %d files came out, %d right, %s\n", what, cabinets > 1 ? "several cabinets" : "one cabinet", got, good, continued ? "some go on" : "none goes on");
  CHECK(placed == (int)FILES + continued && folders >= cabinets && asked == cabinets - 1);
}

int main(void) {
  GetCurrentDirectoryA(sizeof where - 1, where); if (where[strlen(where) - 1] != '\\') strcat(where, "\\");
  for (int i = 0; i < (int)FILES; i++) {
    const char *n = strrchr(files[i].name, '\\'); FILE *f = fopen(n ? n + 1 : files[i].name, "wb");
    for (unsigned k = 0; k < files[i].size; k++) fputc(byte_of(files[i].kind, k), f);
    fclose(f);
  }
  set("packed", "all.cab", 0x7FFFFFFF, 0x7FFFFFFF, tcompTYPE_MSZIP, 0, 0);
  set("stored", "stored.cab", 0x7FFFFFFF, 0x7FFFFFFF, tcompTYPE_NONE, 0, 0);
  set("with free room", "free.cab", 0x7FFFFFFF, 0x7FFFFFFF, tcompTYPE_MSZIP, 1, 0);
  set("LZX", "lzx.cab", 0x7FFFFFFF, 100000, TCOMPfromLZXWindow(21), 0, 0);
  set("a folder for each", "each.cab", 0x7FFFFFFF, 0x7FFFFFFF, tcompTYPE_MSZIP, 0, 1);
  set("small ones", "set1.cab", 90000, 0x7FFFFFFF, tcompTYPE_MSZIP, 0, 0);
  set("small ones, stored", "set1.cab", 70000, 0x7FFFFFFF, tcompTYPE_NONE, 1, 0);
  set("small ones, folders", "set1.cab", 120000, 60000, tcompTYPE_MSZIP, 0, 1);

  // What goes wrong.
  ERF e; CCAB c = { .cb = 60000, .iCab = 1 };
  strcpy(c.szCab, "bad.cab"); strcpy(c.szCabPath, where);
  HFCI h = FCICreate(&e, told_file, take, give, open_it, read_it, write_it, close_it, seek_it, delete_it, temporary, &c, mine);
  CHECK(!FCIAddFile(h, "nowhere.txt", "x", FALSE, next, told, info, tcompTYPE_MSZIP)); printf("no such file: %d %d %d\n", e.erfOper, e.erfType, e.fError);
  CHECK(!FCIFlushCabinet(h, FALSE, next, told)); CHECK(FCIDestroy(h)); CHECK(!FCIDestroy(h));
  h = FCICreate(&e, told_file, take, give, open_it, read_it, write_it, close_it, seek_it, delete_it, temporary, &c, mine);
  CHECK(!e.fError);
  CHECK(!FCIAddFile(h, "word.txt", "x", FALSE, next, told, info, tcompTYPE_QUANTUM)); printf("Quantum: %d\n", e.erfOper); FCIDestroy(h);
  h = FCICreate(&e, told_file, take, give, open_it, read_it, write_it, close_it, seek_it, delete_it, temporary, &c, mine);
  CHECK(!FCIAddFile(h, "noise.bin", "x", FALSE, no_next, told, info, tcompTYPE_NONE)); printf("no next one: %d\n", e.erfOper); FCIDestroy(h);
  strcpy(c.szCabPath, "Q:\\nowhere\\");
  h = FCICreate(&e, told_file, take, give, open_it, read_it, write_it, close_it, seek_it, delete_it, temporary, &c, mine);
  CHECK(FCIAddFile(h, "word.txt", "x", FALSE, next, told, info, tcompTYPE_NONE));
  CHECK(!FCIFlushCabinet(h, FALSE, next, told)); printf("nowhere to write: %d %d\n", e.erfOper, e.erfType); FCIDestroy(h);
  c.cb = 1000; strcpy(c.szCabPath, where);
  h = FCICreate(&e, told_file, take, give, open_it, read_it, write_it, close_it, seek_it, delete_it, temporary, &c, mine);
  int r = FCIAddFile(h, "noise.bin", "x", FALSE, next, told, info, tcompTYPE_NONE); printf("too small for a block: %d %d\n", r, e.erfOper); FCIDestroy(h);
  printf("%d failed\n", failed);
  return failed != 0;
}
