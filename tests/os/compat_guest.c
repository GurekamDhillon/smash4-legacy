/* Synthetic compatibility checks. No physical devices, account data or host saves.
   SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned int u32;
typedef unsigned char u8;
extern void OSReport(const char *, ...);
#define API(r, n, ...) extern r n(__VA_ARGS__)
API(void, exit, int);
API(void, OSSleepTicks, long long);
API(void *, memcpy, void *, const void *, u32);
API(int, WBCSetupCalibration, void);
API(u32, WENCGetEncodeData, void *, u32, const short *, u32, void *);
API(int, ACPMiiWrap, void *, void *, u32, u32);
API(int, ACPMiiUnwrap, void *, void *, u32, u32);
API(void, AOC_DebugRealDeviceAccess, int);
API(int, AOC_ListTitle, u32 *, void *, u32, void *, u32);
API(void *, __ct__Q3_2nn3olv19UploadPostDataParamFv, void *);
API(void, __dt__Q3_2nn3olv15UploadParamBaseFv, void *, u32);
API(u32, AddCommonData__Q3_2nn3olv15UploadParamBaseFUiPCUcT1, void *, u32, void *, u32);
API(u32, GetDataTypeNum__Q3_2nn3olv15UploadParamBaseCFUi, void *, u32);
API(u32, ErrorCode__Q3_2nn4boss10TaskResultCFv, const u32 *);
API(void, FSInit, void);
API(int, FSAddClient, void *, u32);
API(void, FSInitCmdBlock, void *);
API(int, FSReadFile, void *, void *, void *, u32, u32, u32, u32, u32);
API(int, FSWriteFile, void *, void *, const void *, u32, u32, u32, u32, u32);
API(int, FSCloseFile, void *, void *, u32, u32);
API(int, FSRename, void *, void *, const char *, const char *, u32);
API(int, FSFlushQuota, void *, void *, const char *, u32);
API(int, SAVEInit, void);
API(int, SAVEInitSaveDir, u8);
API(int, SAVEOpenFile, void *, void *, u8, const char *, const char *, u32 *, u32);
API(int, SAVEMakeDir, void *, void *, u8, const char *, u32);
API(int, SAVERemove, void *, void *, u8, const char *, u32);
API(int, SAVEGetStat, void *, void *, u8, const char *, void *, u32);
API(int, SAVEFlushQuota, void *, void *, u8, u32);
API(int, SAVERollbackQuota, void *, void *, u8, u32);

#define CHECK(expr) do { ++checks; if (!(expr)) { ++bad; OSReport("BAD line %d\n", __LINE__); } } while (0)
#define ADD AddCommonData__Q3_2nn3olv15UploadParamBaseFUiPCUcT1
#define COUNT GetDataTypeNum__Q3_2nn3olv15UploadParamBaseCFUi
#define MAKE __ct__Q3_2nn3olv19UploadPostDataParamFv
#define CODE ErrorCode__Q3_2nn4boss10TaskResultCFv
#define FS client, block
static u32 bad, checks;
static u8 client[0x1800], block[0xB00], holder[0x1000], other[0x1000], info[0x80];
static u32 state[8], second[8];
static short pcm[7] = {0, 0, 127, -127, 32767, -32768, 12};
volatile u32 pads[2], quit, canvas[30000];

static void services(void) {
  u32 i, n = 77, r;
  u8 one[5], split[5];
  CHECK(!WBCSetupCalibration());
  one[4] = split[4] = 0xdd;
  CHECK(WENCGetEncodeData(state, 1, pcm, 7, one) == 0);
  CHECK(WENCGetEncodeData(state, 2, pcm, 7, one) == 0);
  CHECK(WENCGetEncodeData(state, 0, pcm, 7, one) == 7);
  CHECK(one[0] == 0x08 && one[1] == 0x4f && one[2] == 0x7f && !(one[3] & 15) && one[4] == 0xdd);
  CHECK(WENCGetEncodeData(second, 0, pcm, 2, split) == 2);
  CHECK(WENCGetEncodeData(second, 1, pcm + 2, 5, split + 1) == 5);
  for (i = 0; i < 5; ++i) CHECK(one[i] == split[i]);
  for (i = 0; i < 8; ++i) CHECK(state[i] == second[i]);
  CHECK(WENCGetEncodeData(state, 1, 0, 2, split) == 0);
  holder[0] = 15; other[0] = 12;
  CHECK(ACPMiiWrap(holder, other, 96, 0) == -1800 && holder[0] == 15 && other[0] == 12);
  CHECK(ACPMiiUnwrap(other, holder, 96, 0) == -1800 && holder[0] == 15 && other[0] == 12);
  AOC_DebugRealDeviceAccess(1);
  AOC_DebugRealDeviceAccess(0);
  CHECK(AOC_ListTitle(&n, holder, 1, other, sizeof other) == 0 && n == 0);
  r = 0x00200080; CHECK(!CODE(&r)); r = 0xa0223a00; CHECK(CODE(&r) == 1049999);
  CHECK(MAKE(holder) == holder && MAKE(other) == other);
  CHECK(!COUNT(holder, 3));
  CHECK(ADD(holder, 3, pcm, 4) == 0x01100080);
  CHECK(ADD(holder, 3, pcm, 0) != 0x01100080 && COUNT(holder, 3) == 1);
  CHECK(ADD(holder, 3, pcm, 2) == 0x01100080 && ADD(holder, 4, pcm, 2) == 0x01100080);
  CHECK(COUNT(holder, 3) == 2 && COUNT(holder, 4) == 1 && !COUNT(other, 3));
  CHECK(MAKE(holder) == holder && !COUNT(holder, 4));
  CHECK(ADD(holder, 3, pcm, 2) == 0x01100080);
  __dt__Q3_2nn3olv15UploadParamBaseFv(holder, 0);
  CHECK(MAKE(holder) == holder && !COUNT(holder, 3));
}

static int put(u8 slot, const char *path, const char *mode, u32 value) {
  u32 h;
  if (SAVEOpenFile(FS, slot, path, mode, &h, 0)) return 0;
  int wrote = FSWriteFile(FS, &value, 4, 1, h, 0, 0);
  return !FSCloseFile(FS, h, 0) && wrote == 1;
}
static u32 get(u8 slot, const char *path) {
  u32 h, value = 0;
  if (SAVEOpenFile(FS, slot, path, "r", &h, 0)) return 0;
  int got = FSReadFile(FS, &value, 4, 1, h, 0, 0);
  return !FSCloseFile(FS, h, 0) && got == 1 ? value : 0;
}
static void saves(void) {
  u32 h;
  FSInit(); FSInitCmdBlock(block);
  CHECK(!FSAddClient(client, 0) && !SAVEInit());
  CHECK(SAVERollbackQuota(FS, 2, 0) == -6 && SAVEFlushQuota(FS, 2, 0) == -6);
  CHECK(!SAVEInitSaveDir(1) && !SAVEInitSaveDir(255));
  CHECK(!SAVEMakeDir(FS, 1, "sub", 0));
  CHECK(put(1, "sub/file", "w", 11) && put(255, "file", "w", 13));
  CHECK(!SAVEFlushQuota(FS, 1, 0) && !SAVEFlushQuota(FS, 255, 0));
  CHECK(put(1, "sub/file", "r+", 44) && put(255, "file", "w", 88));
  CHECK(!SAVEOpenFile(FS, 1, "sub/file", "r", &h, 0));
  CHECK(SAVERollbackQuota(FS, 1, 0) == -4 && !FSCloseFile(FS, h, 0));
  CHECK(get(1, "sub/file") == 44 && !SAVERollbackQuota(FS, 1, 0) && get(1, "sub/file") == 11);
  CHECK(get(255, "file") == 88);
  CHECK(!SAVEFlushQuota(FS, 1, 0) && !SAVERollbackQuota(FS, 255, 0) && get(255, "file") == 13);
  CHECK(!FSRename(FS, "/vol/save/80000001/sub", "/vol/save/80000001/other", 0));
  CHECK(FSRename(FS, "/vol/save/80000001/other/file", "/vol/save/common/new", 0) == -10);
  CHECK(!SAVERemove(FS, 1, "other/file", 0) && !SAVERemove(FS, 1, "other", 0));
  CHECK(put(1, "replacement", "w", 22) && !SAVERollbackQuota(FS, 1, 0));
  CHECK(get(1, "sub/file") == 11 && SAVEGetStat(FS, 1, "replacement", info, 0) == -6);
  CHECK(put(1, "sub/file", "w", 77) && !FSFlushQuota(FS, "/vol/save/80000001", 0));
  CHECK(put(1, "sub/file", "w", 99) && !SAVERemove(FS, 1, "sub/file", 0));
  CHECK(!SAVERollbackQuota(FS, 1, 0) && get(1, "sub/file") == 77);
  CHECK(!SAVERollbackQuota(FS, 1, 0));
}
int entry(int argc, char **argv) {
  u32 i = 0;
  services(); saves();
  OSReport("%d checks, %d bad\n", checks, bad);
  while (!quit) {
    u8 encoded[4];
    OSSleepTicks(62156250LL / 60);
    pcm[0] = (short)pads[1];
    if (WENCGetEncodeData(state, 1, pcm, 7, encoded) != 7 ||
        ADD(holder, pads[0] & 3, pcm, 4) != 0x01100080 || !put(1, "sub/file", "r+", pads[1])) ++bad;
    if (pads[0] & 8) bad += SAVEFlushQuota(FS, 1, 0) != 0;
    else bad += SAVERollbackQuota(FS, 1, 0) != 0;
    canvas[i++ % 30000] = get(1, "sub/file") ^ COUNT(holder, 1) ^ encoded[0];
  }
  exit(bad ? 1 : 7);
  return 0;
}
