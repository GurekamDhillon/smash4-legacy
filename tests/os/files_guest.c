/* Reads a made-up game, writes saves, and keeps doing both while the test goes back in time.
   SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned long long u64; typedef long long s64;
#define TICKS 62156250LL
extern void OSReport(const char *f, ...);
#define API(r, n, ...) extern r n(__VA_ARGS__)
/* Clang emits a copy for local aggregate initialization even when freestanding. */
API(void *, memcpy, void *, const void *, u32);
API(void, FSInit, void); API(int, FSAddClient, void *, u32); API(int, FSDelClient, void *, u32); API(void, FSInitCmdBlock, void *);
API(int, FSOpenFile, void *, void *, const char *, const char *, u32 *, u32); API(int, FSCloseFile, void *, void *, u32, u32);
API(int, FSReadFile, void *, void *, void *, u32, u32, u32, u32, u32); API(int, FSReadFileWithPos, void *, void *, void *, u32, u32, u32, u32, u32, u32);
API(int, FSWriteFile, void *, void *, const void *, u32, u32, u32, u32, u32); API(int, FSWriteFileWithPos, void *, void *, const void *, u32, u32, u32, u32, u32, u32);
API(int, FSSetPosFile, void *, void *, u32, u32, u32); API(int, FSGetStat, void *, void *, const char *, void *, u32); API(int, FSGetStatFile, void *, void *, u32, void *, u32);
API(int, FSOpenDir, void *, void *, const char *, u32 *, u32); API(int, FSReadDir, void *, void *, u32, void *, u32); API(int, FSCloseDir, void *, void *, u32, u32);
API(int, FSChangeDir, void *, void *, const char *, u32); API(int, FSGetCwd, void *, void *, char *, u32, u32); API(int, FSMakeDir, void *, void *, const char *, u32);
API(int, FSRemove, void *, void *, const char *, u32); API(int, FSRename, void *, void *, const char *, const char *, u32); API(int, FSGetFreeSpaceSize, void *, void *, const char *, u64 *, u32);
API(int, FSFlushQuota, void *, void *, const char *, u32); API(int, FSGetLastError, void *); API(int, FSGetVolumeState, void *); API(int, FSGetMountSource, void *, void *, int, void *, u32);
API(int, FSOpenFileAsync, void *, void *, const char *, const char *, u32 *, u32, void *); API(int, FSCloseFileAsync, void *, void *, u32, u32, void *);
API(int, SAVEInit, void); API(int, SAVEInitSaveDir, u8); API(int, SAVEOpenFile, void *, void *, u8, const char *, const char *, u32 *, u32); API(int, SAVEOpenDir, void *, void *, u8, const char *, u32 *, u32);
API(int, SAVEGetStat, void *, void *, u8, const char *, void *, u32); API(int, SAVEMakeDir, void *, void *, u8, const char *, u32); API(int, SAVERemove, void *, void *, u8, const char *, u32);
API(int, SAVEFlushQuota, void *, void *, u8, u32); API(int, SAVEGetFreeSpaceSize, void *, void *, u8, u64 *, u32); API(int, SAVEGetSharedDataTitlePath, u64, const char *, char *, u32);
API(int, OSCreateThread, void *, int (*)(int, void *), int, void *, void *, u32, int, u32); API(int, OSResumeThread, void *); API(int, OSJoinThread, void *, int *); API(void, OSSleepTicks, s64);
API(s64, OSGetTime, void); API(void, OSInitMessageQueue, void *, void *, int); API(int, OSReceiveMessage, void *, void *, u32); API(void *, memset, void *, int, u32); API(void, exit, int);

volatile u32 pads[2], quit;
static u32 bad, checks;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; OSReport("BAD line %d: %s\n", __LINE__, #x); } } while (0)
#define IS(call, want) do { int got_ = (call); ++checks; if (got_ != (int)(want)) { ++bad; OSReport("BAD line %d: %s gave %d\n", __LINE__, #call, got_); } } while (0)
static u8 client[0x1700], block[0xA80], client2[0x1700], block2[0xA80];
#define FS client, block
static u8 buf[2000000] __attribute__((aligned(64))); static u32 info[0x64 / 4], entry_info[0x164 / 4];
static u32 seed = 3; static u32 rnd(void) { seed = seed * 1664525u + 1013904223u; return seed >> 8; }
static u32 crc(u32 h, const u8 *p, u32 n) { int k; h = ~h; while (n--) { h ^= *p++; for (k = 0; k < 8; ++k) h = h >> 1 ^ (0xEDB88320u & -(h & 1)); } return ~h; }
static int equal(const char *a, const char *b) { while (*a && *a == *b) ++a, ++b; return *a == *b; }

static void read_game(void) {
  static struct { u32 size, crc; char path[256]; } list[100]; u32 h, n, i, k; char cwd[64]; s64 t;
  IS(FSOpenFile(FS, "/vol/content/list.bin", "r", &h, 0), 0); IS(FSReadFile(FS, &n, 4, 1, h, 0, 0), 1); CHECK(n > 70 && n < 100); IS(FSReadFile(FS, list, sizeof list[0], n + 5, h, 0, 0), n); IS(FSReadFile(FS, buf, 1, 10, h, 0, 0), 0); IS(FSCloseFile(FS, h, 0), 0); IS(FSCloseFile(FS, h, 0), -0x400);
  for (i = 0; i < n; ++i) {
    u32 sum = 0, at = 0; int got;
    IS(FSOpenFile(FS, list[i].path, i & 1 ? "r" : "rb", &h, 0), 0); IS(FSGetStat(FS, list[i].path, info, 0), 0); CHECK(info[4] == list[i].size && info[0] == 0x01000000); IS(FSGetStatFile(FS, h, info, 0), 0); CHECK(info[4] == list[i].size);
    if (i % 3 == 0) { IS(FSReadFile(FS, buf, 1, sizeof buf, h, 0, 0), list[i].size); sum = crc(0, buf, list[i].size); }
    else { while ((got = FSReadFile(FS, buf + 7, 1, 1 + rnd() % 150000, h, 0, 0)) > 0) { sum = crc(sum, buf + 7, got); at += got; } CHECK(got == 0 && at == list[i].size); }
    CHECK(sum == list[i].crc); if (sum != list[i].crc) OSReport("  %s\n", list[i].path);
    if (list[i].size > 100) { u32 pos = rnd() % (list[i].size - 50); u8 a[50], b[50]; IS(FSReadFileWithPos(FS, a, 25, 2, pos, h, 0, 0), 2); IS(FSSetPosFile(FS, h, pos, 0), 0); IS(FSReadFile(FS, b, 1, 50, h, 0, 0), 50); for (k = 0; k < 50 && a[k] == b[k]; ++k) {} CHECK(k == 50); IS(FSReadFileWithPos(FS, a, 100, 1, list[i].size - 50, h, 0, 0), 0); }
    IS(FSCloseFile(FS, h, 0), 0);
  }
  IS(FSOpenFile(FS, "/vol/content/DATA/file07.BIN", "r", &h, 0), 0); t = OSGetTime(); IS(FSReadFile(FS, buf, 1, 1500000, h, 0, 0), 1500000); t = OSGetTime() - t; CHECK(t > TICKS * 15 / 1000 && t < TICKS * 17 / 1000); IS(FSCloseFile(FS, h, 0), 0);
  { u32 other; IS(FSOpenFile(FS, "/vol/content/list.bin", "r", &other, 0), 0); CHECK(other != h && other >> 16 == h >> 16); IS(FSReadFile(FS, buf, 1, 1, h, 0, 0), -0x400); IS(FSCloseFile(FS, h, 0), -0x400); IS(FSCloseFile(FS, other, 0), 0); }
  IS(FSOpenFile(FS, "/vol/content/only_old.txt", "r", &h, 0), -6); IS(FSGetLastError(client), -0x30017); IS(FSOpenFile(FS, "/vol/content/many", "r", &h, 0), -7); IS(FSOpenDir(FS, "/vol/content/list.bin", &h, 0), -8); IS(FSOpenFile(FS, "/vol/content/x", "w", &h, 0), -10); IS(FSOpenFile(FS, "/vol/content/list.bin", "r+", &h, 0), -10);
  IS(FSRemove(FS, "/vol/content/list.bin", 0), -10); IS(FSMakeDir(FS, "/vol/content/new", 0), -10); IS(FSGetStat(FS, "/vol/content/Data", info, 0), 0); CHECK(info[0] == 0x80000000 && info[4] == 0);
  IS(FSOpenDir(FS, "/vol/content/many/", &h, 0), 0); n = 0; while ((k = FSReadDir(FS, h, entry_info, 0)) == 0) { ++n; CHECK(entry_info[0] == 0x01000000 && entry_info[4] >= 9); } CHECK((int)k == -2 && n == 60); IS(FSReadFile(FS, buf, 1, 1, h, 0, 0), -0x400); IS(FSCloseDir(FS, h, 0), 0);
  IS(FSChangeDir(FS, "/vol/content/patch", 0), 0); IS(FSGetCwd(FS, cwd, 64, 0), 0); CHECK(equal(cwd, "/vol/content/patch/")); IS(FSOpenFile(FS, "deep/./er/../er/x", "r", &h, 0), 0); IS(FSCloseFile(FS, h, 0), 0); IS(FSChangeDir(FS, "nothing", 0), -6); IS(FSGetVolumeState(client), 1); IS(FSGetMountSource(FS, 0, buf, 0), -2);
  IS(FSOpenDir(FS, "/vol/content/long", &h, 0), 0); IS(FSReadDir(FS, h, entry_info, 0), 0); CHECK(((char *)entry_info)[0x64 + 201] == 'x' && !((char *)entry_info)[0x64 + 202]); IS(FSCloseDir(FS, h, 0), 0);
}
static u32 told, told_status, told_param;
static void tell(void *c, void *b, int status, u32 param) { ++told; told_status = status; told_param = param; CHECK(c == client2 && b == block2); }
static void async_part(void) {
  static u32 queue[15], messages[4 * 4]; u32 h = 0, m[4], how[3] = {(u32)tell, 77, 0}, by_message[3]; char path[40] = "/vol/content/list.bin", mode[4] = "r";
  OSInitMessageQueue(queue, messages, 4); by_message[0] = 0; by_message[1] = 5; by_message[2] = (u32)queue;
  IS(FSOpenFileAsync(client2, block2, path, mode, &h, 0, how), 0); path[5] = 0; mode[0] = 'q'; CHECK(!told && !h); OSSleepTicks(TICKS / 1000); CHECK(told == 1 && told_status == 0 && told_param == 77 && h);
  IS(FSCloseFileAsync(client2, block2, h, 0, by_message), 0); OSReceiveMessage(queue, m, 1); CHECK(m[3] == 8 && ((u32 *)m[0])[9] == 0 && ((u32 *)m[0])[7] == (u32)client2 && ((u32 *)m[0])[8] == (u32)block2); IS(FSReadFile(client2, block2, buf, 1, 1, h, 0, 0), -0x400);
  IS(FSOpenFileAsync(client2, block2, "/vol/content/none", "r", &h, 0, how), 0); OSSleepTicks(TICKS / 1000); CHECK(told == 2 && (int)told_status == -6);
}
static void save_part(void) {
  u32 h, h2, i, k; static u8 big[300000]; u64 room, room2; char path[200]; int old;
  IS(SAVEInit(), 0); old = SAVEGetStat(FS, 0xFF, "system/data.bin", info, 0) == 0;          /* from the time before */
  if (old) {
    CHECK(info[4] == 300123); IS(SAVEOpenFile(FS, 0xFF, "system/data.bin", "r", &h, 0), 0); IS(FSReadFile(FS, buf, 1, 400000, h, 0, 0), 300123); for (i = 0; i < 300000 && buf[i] == (u8)(i * 7 >> 3); ++i) {} CHECK(i == 300000 && buf[300122] == 9); IS(FSCloseFile(FS, h, 0), 0);
    IS(SAVEGetStat(FS, 1, "gone", info, 0), -6); IS(SAVEGetStat(FS, 1, "empty", info, 0), 0); IS(SAVEGetStat(FS, 1, "folder", info, 0), 0); IS(SAVERemove(FS, 0xFF, "system/data.bin", 0), 0); OSReport("saves from before: ok\n");
  }
  IS(SAVEOpenFile(FS, 2, "x", "w", &h, 0), -6); IS(SAVEInitSaveDir(2), -6); IS(SAVEInitSaveDir(0xFF), 0); IS(SAVEInitSaveDir(1), 0); IS(SAVEInitSaveDir(1), 0); IS(SAVEMakeDir(FS, 0xFF, "system", 0), old ? -5 : 0); IS(SAVEMakeDir(FS, 0xFF, "system", 0), -5); IS(SAVEMakeDir(FS, 0xFF, "a/b", 0), -6);
  IS(SAVEGetFreeSpaceSize(FS, 0xFF, &room, 0), 0); CHECK(room > 100000000);
  IS(SAVEOpenFile(FS, 0xFF, "system/data.bin", "r", &h, 0), -6); IS(SAVEOpenFile(FS, 0xFF, "system/data.bin", "r+", &h, 0), -6); IS(SAVEOpenFile(FS, 0xFF, "system/data.bin", "w", &h, 0), 0);
  for (i = 0; i < sizeof big; ++i) big[i] = i * 7 >> 3;
  for (i = 0; i < sizeof big; i += k) { k = 1 + rnd() % 9000; if (k > sizeof big - i) k = sizeof big - i; IS(FSWriteFile(FS, big + i, 1, k, h, 0, 0), k); }
  IS(FSWriteFileWithPos(FS, "\t", 1, 1, 300122, h, 0, 0), 1); IS(FSReadFileWithPos(FS, buf, 1, 400, 299990, h, 0, 0), 133); CHECK(buf[9] == (u8)(299999 * 7 >> 3) && buf[10] == 0 && buf[131] == 0 && buf[132] == 9);
  IS(SAVEOpenFile(FS, 0xFF, "SYSTEM/data.bin", "r", &h2, 0), 0); IS(FSWriteFile(FS, big, 1, 1, h2, 0, 0), -10); IS(SAVERemove(FS, 0xFF, "system/data.bin", 0), -4); IS(FSCloseFile(FS, h2, 0), 0); IS(FSCloseFile(FS, h, 0), 0); IS(FSReadFile(FS, buf, 1, 1, h2, 0, 0), -0x400);
  IS(SAVEOpenFile(FS, 1, "log", "a", &h, 0), 0); IS(FSWriteFile(FS, "abc", 1, 3, h, 0, 0), 3); IS(FSSetPosFile(FS, h, 0, 0), 0); IS(FSWriteFile(FS, "def", 3, 1, h, 0, 0), 1); IS(FSReadFile(FS, buf, 1, 1, h, 0, 0), -9); IS(FSCloseFile(FS, h, 0), 0);
  IS(SAVEOpenFile(FS, 1, "log", "a+", &h, 0), 0); IS(FSReadFileWithPos(FS, buf, 1, 20, 0, h, 0, 0), 6); CHECK(buf[0] == 'a' && buf[5] == 'f'); IS(FSCloseFile(FS, h, 0), 0);
  IS(FSRename(FS, "/vol/save/80000001/log", "/vol/save/80000001/moved", 0), 0); IS(SAVEGetStat(FS, 1, "log", info, 0), -6); IS(SAVEGetStat(FS, 1, "moved", info, 0), 0); CHECK(info[4] == 6); IS(FSRename(FS, "/vol/save/80000001/moved", "/vol/save/common/system/data.bin", 0), -5); IS(FSRename(FS, "/vol/save/common", "/vol/save/common/system/in", 0), -10); IS(SAVERemove(FS, 1, "moved", 0), 0);
  IS(SAVEOpenFile(FS, 1, "empty", "w", &h, 0), 0); IS(FSCloseFile(FS, h, 0), 0); IS(SAVEOpenFile(FS, 1, "gone", "w", &h, 0), 0); IS(FSWriteFile(FS, big, 1000, 5, h, 0, 0), 5); IS(FSCloseFile(FS, h, 0), 0); IS(SAVEFlushQuota(FS, 1, 0), 0);
  OSSleepTicks(TICKS / 20);                                                                /* the test may store here */
  IS(SAVERemove(FS, 1, "gone", 0), 0); IS(SAVEMakeDir(FS, 1, "folder", 0), old ? -5 : 0); IS(SAVEOpenDir(FS, 1, "", &h, 0), 0); k = 0; while (FSReadDir(FS, h, entry_info, 0) == 0) ++k; CHECK(k == 2); IS(FSCloseDir(FS, h, 0), 0);
  IS(SAVEOpenFile(FS, 0xFF, "system/con.txt", "w", &h, 0), -0x400); IS(SAVEOpenFile(FS, 0xFF, "..\\x", "w", &h, 0), -0x400); IS(SAVEGetSharedDataTitlePath(0x0005001B10042400ULL, "a.b", path, 200), 0); CHECK(equal(path, "/vol/storage_mlc01/sys/title/0005001b/10042400/content/a.b")); IS(FSOpenFile(FS, path, "r", &h, 0), -6);
  /* a gap in a file reads as zeros, also where a deleted file was */
  memset(buf, 0xEE, 60000); IS(SAVEOpenFile(FS, 1, "dirt", "w", &h, 0), 0); IS(FSWriteFile(FS, buf, 1, 60000, h, 0, 0), 60000); IS(FSCloseFile(FS, h, 0), 0); IS(SAVERemove(FS, 1, "dirt", 0), 0);
  IS(SAVEOpenFile(FS, 1, "gap", "w", &h, 0), 0); IS(FSWriteFileWithPos(FS, "x", 1, 1, 50000, h, 0, 0), 1); IS(FSReadFileWithPos(FS, buf, 1, 60000, 0, h, 0, 0), 50001); for (i = 0; i < 50000 && !buf[i]; ++i) {} CHECK(i == 50000 && buf[i] == 'x'); IS(FSCloseFile(FS, h, 0), 0); IS(SAVERemove(FS, 1, "gap", 0), 0);
  /* a full disk says so and loses nothing */
  IS(SAVEOpenFile(FS, 1, "fill", "w", &h, 0), 0); for (i = 0; i < 100 && FSWriteFile(FS, buf, sizeof buf, 1, h, 0, 0) == 1; ++i) {} CHECK(i > 15 && i < 100); IS(FSGetLastError(client), -0x3001C); IS(FSCloseFile(FS, h, 0), 0); IS(SAVERemove(FS, 1, "fill", 0), 0);
  IS(SAVEFlushQuota(FS, 1, 0), 0); IS(FSGetFreeSpaceSize(FS, "/vol/save", &room2, 0), 0); CHECK(room2 > room - 700000);
}
static u32 thread[0x1C0], thread2[0x1C0]; static u8 stack[16384], stack2[16384]; static u32 total;
static int loader(int n, void *unused) {                    /* reads the game while the match goes on */
  static u8 own[80000]; u32 h, k; while (!quit) {
    static const char *const f[4] = {"/vol/content/Data/File07.bin", "/vol/content/Data/new.bin", "/vol/content/Data/File06.bin", "/vol/content/Data/File08.bin"}; u32 r = total * 31 + pads[0];
    if (FSOpenFile(client2, block2, f[r >> 7 & 3], "r", &h, 0)) ++bad; k = FSReadFileWithPos(client2, block2, own, 1, 1 + (r >> 3) % 70000, r % 200000, h, 0, 0); if ((int)k < 0) ++bad; total = total * 33 + crc(0, own, k > 300 ? 300 : k) + k; if (FSCloseFile(client2, block2, h, 0)) ++bad; }
  return 0;
}
static int saver(int n, void *unused) {
  u32 h, i = 0; while (!quit) { char name[8] = "slot0"; ++i; name[4] += (i ^ pads[1]) & 7;
    if (SAVEOpenFile(FS, 1, name, i % 3 ? "a+" : "w", &h, 0)) ++bad; if (FSWriteFile(FS, (void *)&total, 4, 1, h, 0, 0) != 1) ++bad; if (FSWriteFile(FS, buf + (total & 65535), 1, 1 + (total >> 9 & 8191), h, 0, 0) < 0) ++bad; if (FSCloseFile(FS, h, 0)) ++bad;
    if (i % 5 == 0) SAVERemove(FS, 1, "slot3", 0); if (i % 7 == 0) SAVEFlushQuota(FS, 1, 0); OSSleepTicks((total & 1023) * 200); }
  for (i = 0; i < 8; ++i) { char name[8] = "slot0"; name[4] += i; SAVERemove(FS, 1, name, 0); }
  return 0;
}
int entry(int argc, char **argv) {
  int v;
  IS(FSAddClient(client, 0), -0x400); FSInit(); IS(FSAddClient(client, 0), 0); IS(FSAddClient(client2, 0), 0); FSInitCmdBlock(block); FSInitCmdBlock(block2);
  read_game(); async_part(); save_part();
  OSReport("%d checks, %d bad\n", checks, bad);
  OSCreateThread(thread, loader, 0, 0, stack + 16384, 16384, 15, 4); OSCreateThread(thread2, saver, 0, 0, stack2 + 16384, 16384, 14, 1); OSResumeThread(thread); OSResumeThread(thread2);
  OSJoinThread(thread, &v); OSJoinThread(thread2, &v); IS(SAVEFlushQuota(FS, 1, 0), 0); FSDelClient(client, 0);
  exit(bad ? 1 : 7);
  return 0;
}
