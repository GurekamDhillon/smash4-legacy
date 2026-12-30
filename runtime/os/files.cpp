// The console's file functions (FS) and save functions (SAVE). SPDX-License-Identifier: GPL-3.0-or-later
//
// How long a file takes is counted from its size, never measured: loading ends at the same moment on every PC.
// Open files and their positions are in guest memory. Not held in a save state: only the archive, which never changes.
#include "os.h"
#include "../files/content.h"
#include "../files/disk.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace os {
#define OS(name) static void name(Context& c, uint8_t*)
enum : int { OK = 0, END = -2, TOO_MANY = -3, IN_USE = -4, EXISTS = -5, NOT_FOUND = -6, NOT_FILE = -7, NOT_FOLDER = -8, NO_ACCESS = -9, NO_PERMISSION = -10, FULL = -12, FATAL = -0x400 };
constexpr uint64_t COMMAND_TICKS = sched::TICKS_PER_SECOND / 10000;      // 0.1 ms each. Our choice, not measured on a console
constexpr uint64_t BYTES_PER_SECOND = 100000000;                         // the same: faster than the console's disc
static uint64_t ticks_for(uint64_t bytes) { return COMMAND_TICKS + bytes * sched::TICKS_PER_SECOND / BYTES_PER_SECOND; }

// FS_STATE: ready, first and last waiting command, SAVEInit done, then the lock for the one drive
constexpr uint32_t READY = FS_STATE, FIRST = FS_STATE + 4, LAST = FS_STATE + 8, SAVES_READY = FS_STATE + 12, DRIVE = FS_STATE + 0x20;
constexpr uint32_t HANDLES = FS_STATE + 0x1000, HANDLE_STEP = 0x20, MAX_HANDLES = 256;
constexpr uint32_t H_KIND = 0, H_CHECK = 4, H_NODE = 8, H_POS = 12, H_MODE = 16;
enum : uint32_t { H_FREE_ = 0, GAME_FILE = 1, SAVE_FILE = 2, GAME_FOLDER = 3, SAVE_FOLDER = 4 };
enum : uint32_t { READS = 1, WRITES = 2, APPENDS = 4 };
// Inside the game's FSClient and FSCmdBlock, both aligned to 64 bytes
constexpr uint32_t CL_FOLDER = 0, CL_ERROR = 0x15E8, LONGEST_PATH = 0x280;
constexpr uint32_t B_NEXT = 0, B_OP = 4, B_ARGS = 8, B_PATH = 0x40, B_MODE = B_PATH + LONGEST_PATH, B_RESULT = 0x96C;
static uint32_t inner(uint32_t a) { return (a + 63) & ~63u; }
void (*file_note)(const char* what, const char* path, int result);

// ---- paths ----
using Parts = std::vector<std::string>;
static void split(const std::string& s, Parts& to) {
  for (size_t a = 0; a < s.size();) {
    const size_t b = std::min(s.find('/', a), s.size());
    const std::string p = s.substr(a, b - a);
    if (p == "..") { if (!to.empty()) to.pop_back(); }
    else if (!p.empty() && p != ".") to.push_back(p);
    a = b + 1;
  }
}
static Parts parts(Context& c, uint32_t client, const std::string& path) {
  Parts p;
  if (path.empty() || path[0] != '/') split(text(c, inner(client) + CL_FOLDER), p);
  split(path, p);
  return p;
}
struct Place { uint32_t kind = H_FREE_; uint32_t node = 0; int parent = -1; std::string leaf; bool save = false; };
// parent and leaf: where a new file of this name would go in the save data; parent -1 if it cannot
static Place locate(const Parts& p) {
  Place r;
  size_t i = 0;
  if (p.empty()) { r.kind = GAME_FOLDER; return r; }
  if (!content::same_name(p[i++], "vol")) return r;
  if (i < p.size() && content::same_name(p[i], "save")) {
    r.save = true;
    int n = disk::ROOT;
    for (++i; i < p.size(); ++i) {
      if (disk::kind((uint32_t)n) != disk::FOLDER) return r;
      const int k = disk::find((uint32_t)n, p[i]);
      if (i + 1 == p.size()) { r.parent = n; r.leaf = p[i]; }
      if (k < 0) return r;
      n = k;
    }
    r.kind = disk::kind((uint32_t)n) == disk::FOLDER ? SAVE_FOLDER : SAVE_FILE; r.node = (uint32_t)n;
    return r;
  }
  if (!content::count()) return r;
  int n = 0;
  for (; i < p.size(); ++i) if ((n = content::find(n, p[i])) < 0) {
    static const bool trace = std::getenv("S4_TRACE_MISSING") != nullptr;
    static unsigned count = 0;
    if (trace && count < 64) {
      ++count;
      std::fputs("Missing content", stderr);
      for (const auto& part : p) std::fprintf(stderr, "/%.128s", part.c_str());
      std::fputc('\n', stderr);
    }
    return r;
  }
  r.kind = content::node(n).dir ? GAME_FOLDER : GAME_FILE; r.node = (uint32_t)n;
  return r;
}

// ---- open files ----
static uint32_t slot_of(uint32_t handle, bool folder) {
  const uint32_t i = handle >> 16, at = HANDLES + i * HANDLE_STEP;
  if (i >= MAX_HANDLES || (rd32(at + H_CHECK) & 0xFFFF) != (handle & 0xFFFF)) return 0;
  const uint32_t k = rd32(at + H_KIND);
  return k && (k >= GAME_FOLDER) == folder ? at : 0;
}
static bool is_open(uint32_t node) {
  for (uint32_t i = 0; i < MAX_HANDLES; ++i) { const uint32_t at = HANDLES + i * HANDLE_STEP, k = rd32(at); if ((k == SAVE_FILE || k == SAVE_FOLDER) && rd32(at + H_NODE) == node) return true; }
  return false;
}
static int new_handle(uint32_t out, uint32_t kind, uint32_t node, uint32_t mode, uint32_t pos) {
  for (uint32_t i = 0; i < MAX_HANDLES; ++i) {
    const uint32_t at = HANDLES + i * HANDLE_STEP;
    if (rd32(at)) continue;
    const uint32_t check = rd32(at + H_CHECK) % 0xFFFF + 1;               // an old handle never fits a new file
    wr32(at + H_KIND, kind); wr32(at + H_CHECK, check); wr32(at + H_NODE, node); wr32(at + H_POS, pos); wr32(at + H_MODE, mode);
    wr32(out, i << 16 | check);
    return OK;
  }
  return TOO_MANY;
}
static uint32_t size_of(uint32_t h) { const uint32_t n = rd32(h + H_NODE); return rd32(h) == SAVE_FILE ? disk::size(n) : (uint32_t)content::node((int)n).size; }

// ---- the commands. Each runs at one moment, after its time has passed ----
static int open_file(Context& c, const Parts& p, const std::string& mode, uint32_t out) {
  std::string m;
  for (const char ch : mode) if (ch != 'b') m += ch;
  const bool plus = m.size() == 2 && m[1] == '+';
  if (m.empty() || m.size() > 2 || (m.size() == 2 && !plus) || !std::strchr("rwa", m[0])) return FATAL;
  Place at = locate(p);
  if (at.kind == GAME_FOLDER || at.kind == SAVE_FOLDER) return NOT_FILE;
  if (m == "r") return at.kind ? new_handle(out, at.kind, at.node, READS, 0) : NOT_FOUND;
  if (!at.save) return at.kind || m[0] != 'r' ? NO_PERMISSION : NOT_FOUND;   // the game's files cannot be changed
  if (!at.kind) {
    if (m[0] == 'r' || at.parent < 0) return NOT_FOUND;
    if (!disk::good_name(at.leaf)) return FATAL;
    const int n = disk::create(c, (uint32_t)at.parent, at.leaf, disk::FILE_);
    if (n < 0) return FULL;
    at.node = (uint32_t)n;
  } else if (m[0] == 'w' && !disk::resize(c, at.node, 0)) return FULL;
  const bool append = m[0] == 'a';
  return new_handle(out, SAVE_FILE, at.node, WRITES | (append ? APPENDS : 0) | (plus || m[0] == 'w' ? READS : 0), append ? disk::size(at.node) : 0);
}
static void write_stat(Context& c, uint32_t out, const Place& at) {
  fill(c, out, 0, 0x64);
  const bool file = at.kind == GAME_FILE || at.kind == SAVE_FILE;
  wr32(out, file ? 0x01000000 : 0x80000000); wr32(out + 4, 0x777);
  if (file) { const uint32_t n = at.kind == GAME_FILE ? (uint32_t)content::node((int)at.node).size : disk::size(at.node); wr32(out + 0x10, n); wr32(out + 0x14, n); }
  wr32(out + 0x20, at.node + (at.kind == SAVE_FILE || at.kind == SAVE_FOLDER ? 0x40000000 : 0));
}
static int stat(Context& c, const Parts& p, uint32_t out) { const Place at = locate(p); if (!at.kind) return NOT_FOUND; write_stat(c, out, at); return OK; }
static int open_folder(const Parts& p, uint32_t out) {
  const Place at = locate(p);
  if (!at.kind) return NOT_FOUND;
  return at.kind == GAME_FOLDER || at.kind == SAVE_FOLDER ? new_handle(out, at.kind, at.node, READS, 0) : NOT_FOLDER;
}
static int make_folder(Context& c, const Parts& p) {
  const Place at = locate(p);
  if (at.kind) return EXISTS;
  if (!at.save) return NO_PERMISSION;
  if (at.parent < 0) return NOT_FOUND;
  if (!disk::good_name(at.leaf)) return FATAL;
  return disk::create(c, (uint32_t)at.parent, at.leaf, disk::FOLDER) < 0 ? FULL : OK;
}
static int remove(Context& c, const Parts& p) {
  const Place at = locate(p);
  if (!at.kind) return NOT_FOUND;
  if (!at.save || at.node == disk::ROOT) return NO_PERMISSION;
  if (is_open(at.node)) return IN_USE;
  if (at.kind == SAVE_FOLDER && disk::next(at.node, 0) >= 0) return EXISTS;          // not empty
  if (at.kind == SAVE_FOLDER && at.parent == disk::ROOT) return NO_PERMISSION;
  return disk::remove(c, at.node) ? OK : FULL;
}
static int free_space(const Parts& p, uint32_t out) {
  const Place at = locate(p);
  if (!at.kind) return NOT_FOUND;
  wr64(out, at.save ? disk::room() : 0);
  return OK;
}
static uint32_t transfer_bytes(const uint32_t* a) { const uint64_t n = (uint64_t)a[3] * a[4]; return n > 0x7FFFFFFF ? 0x7FFFFFFF : (uint32_t)n; }
static uint32_t will_read(const uint32_t* a, uint32_t handle, const uint32_t* pos) {   // only what is there takes time
  const uint32_t h = slot_of(handle, false);
  if (!h) return 0;
  const uint32_t at = pos ? *pos : rd32(h + H_POS), size = size_of(h);
  return at < size ? std::min(transfer_bytes(a), size - at) : 0;
}
static int read_file(Context& c, const uint32_t* a, uint32_t handle, const uint32_t* pos) {
  const uint32_t h = slot_of(handle, false);
  if (!h) return FATAL;
  if (!(rd32(h + H_MODE) & READS)) return NO_ACCESS;
  if (pos) wr32(h + H_POS, *pos);
  const uint32_t n = will_read(a, handle, pos), at = rd32(h + H_POS), node = rd32(h + H_NODE);
  if (n) {
    if (rd32(h) == SAVE_FILE) copy(c, a[2], disk::data(node) + at, n);
    else {
      uint8_t* to = ppc::span(a[2], n, true);
      if (!to) ppc::fatal(c, "a file read outside memory", a[2]);
      // Not told to the game: the other player's PC would go on without the error
      if (!content::read((int)node, at, to, n)) stop(c, "the .wua could not be read. The file may be damaged");
    }
    wr32(h + H_POS, at + n);
  }
  return a[3] ? (int)(n / a[3]) : OK;
}
static int write_file(Context& c, const uint32_t* a, uint32_t handle, const uint32_t* pos) {
  const uint32_t h = slot_of(handle, false);
  if (!h) return FATAL;
  if (!(rd32(h + H_MODE) & WRITES)) return NO_PERMISSION;
  const uint32_t node = rd32(h + H_NODE), n = transfer_bytes(a), size = disk::size(node);
  const uint32_t at = rd32(h + H_MODE) & APPENDS ? size : pos ? *pos : rd32(h + H_POS);
  if (n) {
    if (at > disk::SIZE || !disk::resize(c, node, std::max(size, at + n))) return FULL;
    copy(c, disk::data(node) + at, a[2], n);
  }
  wr32(h + H_POS, at + n);
  return a[3] ? (int)(n / a[3]) : OK;
}

// One drive: commands from several threads go one after another
static int32_t error_code(int r) {
  switch (r) {
    case END: return -0x30004; case TOO_MANY: return -0x30013; case IN_USE: return -0x30015; case EXISTS: return -0x30016; case NOT_FOUND: return -0x30017;
    case NOT_FILE: return -0x30028; case NOT_FOLDER: return -0x30029; case NO_ACCESS: return -0x30019; case NO_PERMISSION: return -0x3001A; case FULL: return -0x3001C;
    case FATAL: return -0x30021; default: return 0;
  }
}
template <typename F> static int command(uint32_t client, uint64_t ticks, F f) {
  guest_sync::mutex_lock(DRIVE);
  sched::sleep(ticks);
  const int r = f();                                     // text lives only in here: see the rule in scheduler.h
  if (client) wr32(inner(client) + CL_ERROR, (uint32_t)error_code(r));
  guest_sync::mutex_unlock(DRIVE);
  return r;
}
static int noted(const char* what, const std::string& path, int r) { if (r < 0 && r != END && file_note) file_note(what, path.c_str(), r); return r; }
struct Regs { uint32_t v[8]; uint32_t operator[](int i) const { return v[i]; } };   // the arguments, before any waiting
static Regs regs(Context& c) { Regs r; for (int i = 0; i < 8; ++i) r.v[i] = c.r[3 + i]; return r; }
// The path is read once the command's turn comes. The caller waits, so it is still there
template <typename F> static int on_path(Context& c, const Regs& a, const char* what, F f) {
  return command(a[0], COMMAND_TICKS, [&] { const std::string s = text(c, a[2]); return noted(what, s, f(parts(c, a[0], s))); });
}

OS(FSInit) { (void)c; wr32(READY, 1); }
OS(FSShutdown) { (void)c; }
OS(FSAddClient) {
  const uint32_t client = arg(c, 0);
  if (!client || !rd32(READY)) { ret(c, (uint32_t)FATAL); return; }
  fill(c, inner(client), 0, 0x1620); ppc::st8(c, ppc::g_memory, inner(client) + CL_FOLDER, '/');
  ret(c, OK);
}
OS(FSDelClient) { ret(c, arg(c, 0) ? OK : (uint32_t)FATAL); }
OS(FSInitCmdBlock) { if (const uint32_t b = arg(c, 0)) fill(c, b, 0, 0xA80); }
OS(FSSetCmdPriority) { ret(c, OK); }
OS(FSSetStateChangeNotification) { (void)c; }            // the game's drive never changes state
OS(FSGetVolumeState) { ret(c, 1); }
OS(FSGetLastError) { ret(c, rd32(inner(arg(c, 0)) + CL_ERROR)); }
OS(FSGetLastErrorCodeForViewer) { ret(c, 0); }
OS(FSGetMountSource) { ret(c, (uint32_t)END); }          // no SD card
OS(FSGetCwd) {
  const Regs a = regs(c);
  ret(c, (uint32_t)command(a[0], COMMAND_TICKS, [&]() -> int {
    const std::string s = text(c, inner(a[0]) + CL_FOLDER);
    if (s.size() + 1 > a[3]) return FATAL;
    for (size_t i = 0; i <= s.size(); ++i) ppc::st8(c, ppc::g_memory, a[2] + (uint32_t)i, (uint8_t)s.c_str()[i]);
    return OK;
  }));
}
OS(FSChangeDir) {
  const Regs a = regs(c);
  ret(c, (uint32_t)on_path(c, a, "folder", [&](const Parts& p) -> int {
    std::string s = "/";
    for (const std::string& k : p) s += k + "/";
    if (s.size() >= LONGEST_PATH) return FATAL;
    const Place at = locate(p);
    if (!at.kind) return NOT_FOUND;
    if (at.kind != GAME_FOLDER && at.kind != SAVE_FOLDER) return NOT_FOLDER;
    for (size_t i = 0; i <= s.size(); ++i) ppc::st8(c, ppc::g_memory, inner(a[0]) + CL_FOLDER + (uint32_t)i, (uint8_t)s.c_str()[i]);
    return OK;
  }));
}
OS(FSOpenFile) { const Regs a = regs(c); ret(c, (uint32_t)on_path(c, a, "open", [&](const Parts& p) { return open_file(c, p, text(c, a[3]), a[4]); })); }
OS(FSOpenDir) { const Regs a = regs(c); ret(c, (uint32_t)on_path(c, a, "open folder", [&](const Parts& p) { return open_folder(p, a[3]); })); }
OS(FSGetStat) { const Regs a = regs(c); ret(c, (uint32_t)on_path(c, a, "look at", [&](const Parts& p) { return stat(c, p, a[3]); })); }
OS(FSMakeDir) { const Regs a = regs(c); ret(c, (uint32_t)on_path(c, a, "make folder", [&](const Parts& p) { return make_folder(c, p); })); }
OS(FSRemove) { const Regs a = regs(c); ret(c, (uint32_t)on_path(c, a, "delete", [&](const Parts& p) { return remove(c, p); })); }
OS(FSGetFreeSpaceSize) { const Regs a = regs(c); ret(c, (uint32_t)on_path(c, a, "free space", [&](const Parts& p) { return free_space(p, a[3]); })); }
OS(FSRename) {
  const Regs a = regs(c);
  ret(c, (uint32_t)on_path(c, a, "rename", [&](const Parts& p) -> int {
    const Parts q = parts(c, a[0], text(c, a[3]));
    const Place from = locate(p), to = locate(q);
    if (!from.kind) return NOT_FOUND;
    if (!from.save || from.node == disk::ROOT || !to.save) return NO_PERMISSION;
    if (to.kind && to.node != from.node) return EXISTS;
    if (to.parent < 0) return NOT_FOUND;
    if (!disk::good_name(to.leaf)) return FATAL;
    if (is_open(from.node)) return IN_USE;
    if (from.kind == SAVE_FOLDER && q.size() > p.size() && std::equal(p.begin(), p.end(), q.begin(), content::same_name)) return NO_PERMISSION;   // into itself
    if ((from.kind == SAVE_FOLDER && from.parent == disk::ROOT) ||
        disk::quota((uint32_t)from.parent) != disk::quota((uint32_t)to.parent)) return NO_PERMISSION;
    return disk::move(c, from.node, (uint32_t)to.parent, to.leaf) ? OK : FULL;
  }));
}
static int close_file(uint32_t handle, bool folder) { const uint32_t h = slot_of(handle, folder); if (!h) return FATAL; wr32(h, H_FREE_); return OK; }
OS(FSCloseFile) { const Regs a = regs(c); ret(c, (uint32_t)command(a[0], COMMAND_TICKS, [&] { return close_file(a[2], false); })); }
OS(FSCloseDir) { const Regs a = regs(c); ret(c, (uint32_t)command(a[0], COMMAND_TICKS, [&] { return close_file(a[2], true); })); }
OS(FSReadDir) {
  const Regs a = regs(c);
  ret(c, (uint32_t)command(a[0], COMMAND_TICKS, [&]() -> int {
    const uint32_t h = slot_of(a[2], true);
    if (!h) return FATAL;
    Place at; std::string name; const uint32_t node = rd32(h + H_NODE), pos = rd32(h + H_POS);
    if (rd32(h) == GAME_FOLDER) {
      if (!content::count() || pos >= content::node((int)node).count) return END;
      at.node = content::node((int)node).first + pos; name = content::node((int)at.node).name;
      at.kind = content::node((int)at.node).dir ? GAME_FOLDER : GAME_FILE; wr32(h + H_POS, pos + 1);
    } else {
      const int n = disk::next(node, pos);
      if (n < 0) return END;
      at.node = (uint32_t)n; name = disk::name(at.node); at.kind = disk::kind(at.node) == disk::FOLDER ? SAVE_FOLDER : SAVE_FILE; wr32(h + H_POS, at.node + 1);
    }
    write_stat(c, a[3], at);
    fill(c, a[3] + 0x64, 0, 256);
    for (size_t i = 0; i < name.size() && i < 255; ++i) ppc::st8(c, ppc::g_memory, a[3] + 0x64 + (uint32_t)i, (uint8_t)name[i]);
    return OK;
  }));
}
OS(FSGetStatFile) {
  const Regs a = regs(c);
  ret(c, (uint32_t)command(a[0], COMMAND_TICKS, [&]() -> int {
    const uint32_t h = slot_of(a[2], false);
    if (!h) return FATAL;
    Place at; at.kind = rd32(h); at.node = rd32(h + H_NODE); write_stat(c, a[3], at);
    return OK;
  }));
}
OS(FSSetPosFile) {
  const Regs a = regs(c);
  ret(c, (uint32_t)command(a[0], COMMAND_TICKS, [&]() -> int { const uint32_t h = slot_of(a[2], false); if (!h) return FATAL; wr32(h + H_POS, a[3]); return OK; }));
}
// client, block, buffer, size of one, how many, [position,] file
OS(FSReadFile) { const Regs a = regs(c); ret(c, (uint32_t)command(a[0], ticks_for(will_read(a.v, a[5], nullptr)), [&] { return read_file(c, a.v, a[5], nullptr); })); }
OS(FSReadFileWithPos) { const Regs a = regs(c); ret(c, (uint32_t)command(a[0], ticks_for(will_read(a.v, a[6], &a.v[5])), [&] { return read_file(c, a.v, a[6], &a.v[5]); })); }
OS(FSWriteFile) { const Regs a = regs(c); ret(c, (uint32_t)command(a[0], ticks_for(transfer_bytes(a.v)), [&] { return write_file(c, a.v, a[5], nullptr); })); }
OS(FSWriteFileWithPos) { const Regs a = regs(c); ret(c, (uint32_t)command(a[0], ticks_for(transfer_bytes(a.v)), [&] { return write_file(c, a.v, a[6], &a.v[5]); })); }
OS(FSFlushQuota) {
  const Regs a = regs(c);
  ret(c, (uint32_t)on_path(c, a, "flush quota", [&](const Parts& p) -> int {
    const Place at = locate(p);
    if (!at.kind) return NOT_FOUND;
    if (!at.save) return NO_PERMISSION;
    disk::flushed(c, disk::quota(at.node)); return OK;
  }));
}

// ---- commands that do not wait: a thread of ours runs them in order and then tells the game ----
enum : uint32_t { OP_OPEN = 1, OP_CLOSE = 2 };
constexpr uint32_t FILE_KEY = FILE_THREAD + 2;
static void queue(Context& c, const Regs& a, uint32_t op, uint32_t tell) {
  const uint32_t b = inner(a[1]);
  const bool callback = tell && rd32(tell), message = tell && rd32(tell + 8);
  if (!rd32(READY) || !a[0] || !a[1] || callback == message) { ret(c, (uint32_t)FATAL); return; }
  if (rd32(b + B_OP)) stop(c, "a file command block used twice at once");
  for (int i = 0; i < 6; ++i) wr32(b + B_ARGS + i * 4, a[i]);
  if (op == OP_OPEN) {                                   // the caller may throw away its texts at once
    const std::string path = text(c, a[2]), mode = text(c, a[3]);
    if (path.size() >= LONGEST_PATH || mode.size() >= 16) { ret(c, (uint32_t)FATAL); return; }
    fill(c, b + B_PATH, 0, LONGEST_PATH + 16);
    for (size_t i = 0; i < path.size(); ++i) ppc::st8(c, ppc::g_memory, b + B_PATH + (uint32_t)i, (uint8_t)path[i]);
    for (size_t i = 0; i < mode.size(); ++i) ppc::st8(c, ppc::g_memory, b + B_MODE + (uint32_t)i, (uint8_t)mode[i]);
  }
  for (int i = 0; i < 3; ++i) wr32(b + B_RESULT + i * 4, rd32(tell + i * 4));
  wr32(b + B_RESULT + 0x0C, b + B_RESULT); wr32(b + B_RESULT + 0x18, 8);             // the message: this result, kind 8
  wr32(b + B_RESULT + 0x1C, a[0]); wr32(b + B_RESULT + 0x20, a[1]);
  wr32(b + B_OP, op); wr32(b + B_NEXT, 0);
  if (const uint32_t last = rd32(LAST)) wr32(last + B_NEXT, b); else wr32(FIRST, b);
  wr32(LAST, b);
}
OS(FSOpenFileAsync) { const Regs a = regs(c); ret(c, OK); queue(c, a, OP_OPEN, a[6]); sched::wake(FILE_KEY); }
OS(FSCloseFileAsync) { const Regs a = regs(c); ret(c, OK); queue(c, a, OP_CLOSE, a[4]); sched::wake(FILE_KEY); }
OS(file_loop) {
  for (;;) {
    const uint32_t b = rd32(FIRST);
    if (!b) { sched::wait(FILE_KEY); continue; }
    wr32(FIRST, rd32(b + B_NEXT));
    if (!rd32(FIRST)) wr32(LAST, 0);
    Regs a;
    for (int i = 0; i < 8; ++i) a.v[i] = i < 6 ? rd32(b + B_ARGS + i * 4) : 0;
    int r = OK;
    if (rd32(b + B_OP) == OP_OPEN) { a.v[2] = b + B_PATH; a.v[3] = b + B_MODE; r = on_path(c, a, "open", [&](const Parts& p) { return open_file(c, p, text(c, a[3]), a[4]); }); }
    else r = command(a[0], COMMAND_TICKS, [&] { return close_file(a[2], false); });
    wr32(b + B_OP, 0);                                   // from here on the game may use the block again
    wr32(b + B_RESULT + 0x24, (uint32_t)r);
    const uint32_t f = rd32(b + B_RESULT), param = rd32(b + B_RESULT + 4), q = rd32(b + B_RESULT + 8);
    if (f) { c.r[6] = param; call_guest(c, f, a[0], a[1], (uint32_t)r); }
    else { guest_sync::Message m; for (int i = 0; i < 4; ++i) m.v[i] = rd32(b + B_RESULT + 0x0C + i * 4); guest_sync::queue_send(q, m, true, false); }
  }
}

// ---- SAVE: the same, under /vol/save/common or /vol/save/<player> ----
static bool save_path(uint32_t slot, const std::string& s, Parts& p) {
  slot &= 0xFF;
  if (slot != 0xFF && slot != 1) return false;           // one player account
  char who[9]; std::snprintf(who, sizeof who, "%08x", ACCOUNT);
  p = {"vol", "save", slot == 0xFF ? "common" : who};
  Parts rest; split(s, rest);
  p.insert(p.end(), rest.begin(), rest.end());
  return true;
}
template <typename F> static int on_save(Context& c, const Regs& a, const char* what, F f) {
  return command(a[0], COMMAND_TICKS, [&]() -> int { const std::string s = a[3] ? text(c, a[3]) : ""; Parts p; return save_path(a[2], s, p) ? noted(what, "save: " + s, f(p)) : NOT_FOUND; });
}
OS(SAVEInit) { wr32(SAVES_READY, 1); ret(c, OK); }
OS(SAVEInitSaveDir) {
  const uint32_t slot = arg(c, 0);
  ret(c, (uint32_t)command(0, COMMAND_TICKS, [&]() -> int { Parts p; if (!save_path(slot, "", p)) return NOT_FOUND; const int r = make_folder(c, p); return r == EXISTS ? OK : r; }));
}
OS(SAVEOpenFile) { const Regs a = regs(c); ret(c, (uint32_t)on_save(c, a, "open", [&](const Parts& p) { return open_file(c, p, text(c, a[4]), a[5]); })); }
OS(SAVEOpenDir) { const Regs a = regs(c); ret(c, (uint32_t)on_save(c, a, "open folder", [&](const Parts& p) { return open_folder(p, a[4]); })); }
OS(SAVEGetStat) { const Regs a = regs(c); ret(c, (uint32_t)on_save(c, a, "look at", [&](const Parts& p) { return stat(c, p, a[4]); })); }
OS(SAVEMakeDir) { const Regs a = regs(c); ret(c, (uint32_t)on_save(c, a, "make folder", [&](const Parts& p) { return make_folder(c, p); })); }
OS(SAVERemove) { const Regs a = regs(c); ret(c, (uint32_t)on_save(c, a, "delete", [&](const Parts& p) { return remove(c, p); })); }
static void save_quota(Context& c, bool revert) {
  Regs a = regs(c);
  a.v[3] = 0;                                            // argument four is an error mask, not a path
  ret(c, (uint32_t)on_save(c, a, revert ? "roll back quota" : "flush quota", [&](const Parts& p) -> int {
    const Place at = locate(p);
    if (at.kind != SAVE_FOLDER) return NOT_FOUND;
    if (revert) {
      // A restored node can have a different identity. Never leave a live
      // handle pointing at it or at a removed node.
      for (uint32_t i = 0; i < MAX_HANDLES; ++i) {
        const uint32_t h = HANDLES + i * HANDLE_STEP, kind = rd32(h);
        if ((kind == SAVE_FILE || kind == SAVE_FOLDER) && disk::quota(rd32(h + H_NODE)) == at.node) return IN_USE;
      }
      disk::rollback(c, at.node);
    } else disk::flushed(c, at.node);
    return OK;
  }));
}
OS(SAVEFlushQuota) { save_quota(c, false); }
OS(SAVERollbackQuota) { save_quota(c, true); }
OS(SAVEGetFreeSpaceSize) {
  Regs a = regs(c); const uint32_t out = a[3]; a.v[3] = 0;
  ret(c, (uint32_t)on_save(c, a, "free space", [&](const Parts& p) { return free_space(p, out); }));
}
static void other_title(Context& c, const char* shape) {     // title id in r3:r4, then name, buffer, its size
  char s[1024];
  const int n = std::snprintf(s, sizeof s, shape, arg(c, 0), arg(c, 1), text(c, arg(c, 2)).c_str());
  const bool fits = n >= 0 && (uint32_t)n < arg(c, 4) && n < (int)sizeof s;
  if (fits) for (int i = 0; i <= n; ++i) ppc::st8(c, ppc::g_memory, arg(c, 3) + (uint32_t)i, (uint8_t)s[i]);
  ret(c, fits ? OK : (uint32_t)FATAL);
}
OS(SAVEGetSharedDataTitlePath) { other_title(c, "/vol/storage_mlc01/sys/title/%08x/%08x/content/%s"); }
OS(SAVEGetSharedSaveDataPath) { other_title(c, "/vol/storage_mlc01/usr/save/%08x/%08x/user/common/%s"); }

void init_files(Context& c) {
  fill(c, FS_STATE, 0, 0x1000 + MAX_HANDLES * HANDLE_STEP);
  guest_sync::mutex_init(DRIVE);
  disk::format(c);
  if (!make_thread(c, FILE_THREAD, native(file_loop), 0, 0, STACKS + 7 * STACK_STEP, 0x10000, -1, 2)) stop(c, "no room for the file thread");
  sched::resume(FILE_THREAD);
}

#define E(n) {#n, n}
static const Entry list[] = {E(FSInit), E(FSShutdown), E(FSAddClient), E(FSDelClient), E(FSInitCmdBlock), E(FSSetCmdPriority), E(FSSetStateChangeNotification), E(FSGetVolumeState),
  E(FSGetLastError), E(FSGetLastErrorCodeForViewer), E(FSGetMountSource), E(FSGetCwd), E(FSChangeDir), E(FSOpenFile), E(FSOpenDir), E(FSGetStat), E(FSMakeDir), E(FSRemove),
  E(FSGetFreeSpaceSize), E(FSRename), E(FSCloseFile), E(FSCloseDir), E(FSReadDir), E(FSGetStatFile), E(FSSetPosFile), E(FSReadFile), E(FSReadFileWithPos), E(FSWriteFile),
  E(FSWriteFileWithPos), E(FSFlushQuota), E(FSOpenFileAsync), E(FSCloseFileAsync)};
static const Entry saves[] = {E(SAVEInit), E(SAVEInitSaveDir), E(SAVEOpenFile), E(SAVEOpenDir), E(SAVEGetStat), E(SAVEMakeDir), E(SAVERemove), E(SAVEGetFreeSpaceSize),
  E(SAVEFlushQuota), E(SAVERollbackQuota), E(SAVEGetSharedDataTitlePath), E(SAVEGetSharedSaveDataPath)};
const Module files_module = {"coreinit", list, sizeof list / sizeof *list};
const Module saves_module = {"nn_save", saves, sizeof saves / sizeof *saves};
}  // namespace os
