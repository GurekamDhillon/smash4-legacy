// Miiverse (nn_olv2) and background downloads (nn_boss) on a console that is never connected. Objects are filled and
// read back as on the console; whatever needs the network fails at once. Field places come from Cemu's and decaf's
// class definitions; no code was copied. Places marked "ours" are not known, but the game only uses them through
// these functions. SPDX-License-Identifier: GPL-3.0-or-later
#include "os.h"
#include <algorithm>
#include <cstring>

namespace os {
#define OS(name) static void name(Context& c, uint8_t*)
constexpr uint32_t ONLINE = OS_AREA + 0x98000, ONLINE_SIZE = 0x2000;
constexpr uint32_t BOSS_USERS = ONLINE, OPT_OUT = ONLINE + 4, OLV_READY = ONLINE + 8;
constexpr uint32_t VTABLES = ONLINE + 0x100, VTABLE_STEP = 0x28;
constexpr uint32_t TASKS = ONLINE + 0x800, MAX_TASKS = 64, TASK_STEP = 0x18;     // {in use, account, name (8), times run, 0}
static_assert(TASKS + MAX_TASKS * TASK_STEP <= ONLINE + ONLINE_SIZE);

static uint32_t r8(Context& c, uint32_t a) { return ppc::ld8(c, ppc::g_memory, a); }
static uint32_t r16(Context& c, uint32_t a) { return ppc::ld16(c, ppc::g_memory, a); }
static void w8(Context& c, uint32_t a, uint32_t v) { ppc::st8(c, ppc::g_memory, a, (uint8_t)v); }

// ---- objects ----
// A constructor called without an object makes one: 8 bytes in front say so to the destructor
constexpr uint32_t MADE = 0xCAFE4321;
static uint32_t self(Context& c, uint32_t size) {
  if (const uint32_t p = arg(c, 0)) return p;
  const uint32_t v = variable("MEMAllocFromDefaultHeapEx"), f = v ? rd32(v) : 0;          // the game may have put its own there
  const uint32_t at = f ? call_guest(c, f, size + 8, 8) : heap_alloc(c, rd32(BASE_HEAPS + 4), size + 8, 8);
  if (!at) return 0;
  wr32(at, MADE); wr32(at + 4, size);
  return at + 8;
}
OS(destroy) {                                            // r4, lowest bit: give the memory back too
  const uint32_t p = arg(c, 0);
  if (!p || !(arg(c, 1) & 1)) return;
  if (rd32(p - 8) != MADE) stop(c, "an online object is deleted that these functions did not make");
  wr32(p - 8, 0);
  const uint32_t v = variable("MEMFreeToDefaultHeap"), f = v ? rd32(v) : 0;
  if (f) call_guest(c, f, p - 8); else heap_free(c, rd32(BASE_HEAPS + 4), p - 8);
}
// Vtables: entries of 8 bytes, address in the second half. First the type (not given), then the destructor.
// Settings have two more, which the console calls around registering a task
enum Kind : uint32_t { TITLE, TASK, STORAGE, NS_DATA, NBDL, PLAY_REPORT, DATA_STORE, UPLOADED };
OS(before_register) { ret(c, 0x00200080); }
OS(after_register) { (void)c; }
OS(storage_dt);
static uint32_t vtable(Kind k) {
  const uint32_t at = VTABLES + k * VTABLE_STEP;
  if (!rd32(at + 12)) {
    wr32(at + 12, native(k == STORAGE ? storage_dt : destroy));
    if (k >= NBDL && k <= DATA_STORE) { wr32(at + 20, native(before_register)); wr32(at + 28, native(after_register)); }
  }
  return at;
}
template <uint32_t AT> static void get32(Context& c, uint8_t*) { ret(c, rd32(arg(c, 0) + AT)); }
template <uint32_t AT> static void get8(Context& c, uint8_t*) { ret(c, r8(c, arg(c, 0) + AT)); }
template <uint32_t AT> static void place(Context& c, uint8_t*) { ret(c, arg(c, 0) + AT); }
OS(zero) { ret(c, 0); }
OS(zero64) { ret64(c, 0); }
static uint32_t length(Context& c, uint32_t s, uint32_t most) { uint32_t n = 0; while (n < most && r8(c, s + n)) ++n; return n; }
static uint32_t wide_length(Context& c, uint32_t s, uint32_t most) { uint32_t n = 0; while (n < most && r16(c, s + n * 2)) ++n; return n; }
static void put_text(Context& c, uint32_t to, uint32_t from, uint32_t room) { const uint32_t n = length(c, from, room - 1); copy(c, to, from, n); w8(c, to + n, 0); }

// ---- Miiverse ----
constexpr uint32_t olv_error(uint32_t code) { return 0xC1100000 | code << 7; }            // the caller's mistake
constexpr uint32_t olv_status(uint32_t code) { return 0xA1100000 | code << 7; }           // something went wrong. Shown as 115-code
constexpr uint32_t OLV_OK = 0x01100080, BAD_PARAMETER = olv_error(201), BAD_DATA = olv_error(202), BAD_SIZE = olv_error(203), NO_POINTER = olv_error(204), NOT_READY = olv_error(205),
  READY_ALREADY = olv_error(206), NOT_ONLINE = olv_error(207), NO_DATA = olv_error(208), BAD_WORK_SIZE = olv_error(209), REQUEST_FAILED = olv_status(2003), POST_CANCELED = olv_status(301);
constexpr uint32_t PARAM = 0x1000, SMALL_PARAM = 0x40, UPLOADED_SIZE = 0xC208, COMMUNITY = 0x12000;

template <uint32_t AT> static void set32(Context& c, uint8_t*) { wr32(arg(c, 0) + AT, arg(c, 1)); ret(c, OLV_OK); }
template <uint32_t AT> static void set_community(Context& c, uint8_t*) { if (arg(c, 1) == ~0u) ret(c, BAD_PARAMETER); else set32<AT>(c, nullptr); }
template <uint32_t AT, uint32_t LEAST, uint32_t WRONG> static void set_buffer(Context& c, uint8_t*) {      // address, then size
  if (!arg(c, 1)) { ret(c, NO_POINTER); return; }
  if (arg(c, 2) < LEAST) { ret(c, WRONG); return; }
  wr32(arg(c, 0) + AT, arg(c, 1)); wr32(arg(c, 0) + AT + 4, arg(c, 2)); ret(c, OLV_OK);
}
template <uint32_t AT> static void set_max_text(Context& c, uint8_t*) { if (arg(c, 1) >= 256) ret(c, BAD_PARAMETER); else set32<AT>(c, nullptr); }
template <uint32_t AT> static void set_post(Context& c, uint8_t*) {        // a post's name has 22 letters
  const uint32_t to = arg(c, 0) + AT, from = arg(c, 1);
  if (!from) { ret(c, NO_POINTER); return; }
  fill(c, to, 0, 32);
  if (length(c, from, 23) > 22) { ret(c, BAD_PARAMETER); return; }
  put_text(c, to, from, 23); ret(c, OLV_OK);
}
OS(test_flags) { ret(c, (rd32(arg(c, 0)) & arg(c, 1)) != 0); }
template <uint32_t AT, uint32_t FLAG> static void get_text(Context& c, uint8_t*) {        // 16-bit letters, their number after them
  const uint32_t p = arg(c, 0), to = arg(c, 1), n = arg(c, 2), room = AT == 0x0C ? 128 : 256;
  if (!to) { ret(c, NO_POINTER); return; }
  if (!n) { ret(c, BAD_SIZE); return; }
  if (!(rd32(p) & FLAG)) { ret(c, NO_DATA); return; }
  fill(c, to, 0, n * 2);
  const uint32_t limit = std::min(n, room), most = AT == 0x110 ? limit : std::min(limit, rd32(p + AT + room * 2));      // the console ignores a description's
  copy(c, to, p + AT, wide_length(c, p + AT, most) * 2); ret(c, OLV_OK);
}
template <uint32_t AT, uint32_t FLAG, bool ASKS_SIZE> static void get_app_data(Context& c, uint8_t*) {
  const uint32_t p = arg(c, 0), to = arg(c, 1), size = arg(c, 2), n = std::min({arg(c, 3), rd32(p + AT + 1024), 1024u});
  if (!to) { ret(c, NO_POINTER); return; }
  if (ASKS_SIZE && !arg(c, 3)) { ret(c, BAD_SIZE); return; }
  if (!(rd32(p) & FLAG)) { ret(c, NO_DATA); return; }
  copy(c, to, p + AT, n);
  if (size) wr32(size, n);
  ret(c, OLV_OK);
}

OS(InitializeParam) { const uint32_t p = self(c, SMALL_PARAM); if (p) { for (uint32_t k = 0; k < 0x18; k += 4) wr32(p + k, 0); wr32(p + 4, 7039); } ret(c, p); }
OS(SetSysArgs) {
  if (!arg(c, 1)) { ret(c, NO_POINTER); return; }
  if (!arg(c, 2)) { ret(c, BAD_PARAMETER); return; }
  wr32(arg(c, 0) + 0x10, arg(c, 1)); wr32(arg(c, 0) + 0x14, arg(c, 2)); ret(c, OLV_OK);
}
static uint32_t start_olv(uint32_t p) {
  if (rd32(OLV_READY)) return READY_ALREADY;
  if (!p || !rd32(p + 8)) return NO_POINTER;
  if (rd32(p + 12) < 0x10000) return BAD_WORK_SIZE;
  if (!(rd32(p) & 1)) return REQUEST_FAILED;             // asked to connect. Bit 0 asks to stay offline
  wr32(OLV_READY, 1);
  return OLV_OK;
}
OS(OlvInitialize) { ret(c, start_olv(arg(c, 0))); }
OS(OlvFinalize) { wr32(OLV_READY, 0); ret(c, OLV_OK); }
OS(SwitchToOnlineMode) { ret(c, rd32(OLV_READY) ? REQUEST_FAILED : NOT_READY); }
OS(OlvCancel) { ret(c, rd32(OLV_READY) ? OLV_OK : NOT_READY); }                            // nothing is ever running
OS(needs_network) { ret(c, rd32(OLV_READY) ? NOT_ONLINE : NOT_READY); }
OS(DownloadPostDataList) {
  if (const uint32_t topic = arg(c, 0)) { fill(c, topic, 0, 0x1000); if (arg(c, 4)) wr32(topic + 4, rd32(arg(c, 4) + 4)); }
  if (arg(c, 2)) wr32(arg(c, 2), 0);
  needs_network(c, nullptr);
}
OS(DownloadCommunityDataList) { if (arg(c, 1)) wr32(arg(c, 1), 0); needs_network(c, nullptr); }
OS(post_result) { ret(c, POST_CANCELED); }               // the program that writes posts was never started
OS(GetErrorCode) {                                       // 1150000 and up: the number the player would see
  const uint32_t r = rd32(arg(c, 0)); const bool other = (r >> 27 & 3) == 3;
  const uint32_t module = r >> 20 & (other ? 0x7F : 0x1FF), code = (r & (other ? 0x3FF : 0xFFFFF)) >> 7;
  ret(c, module == 17 && r >> 31 ? 1150000 + code : 1159999);
}

// Started from Miiverse: never, so it stays empty. Ours: {flags, post}
OS(MainAppParam) { const uint32_t p = self(c, PARAM); if (p) { wr32(p, 0); wr32(p + 4, 0); } ret(c, p); }
OS(OlvInitializeMain) { if (const uint32_t p = arg(c, 0)) { wr32(p, 0); wr32(p + 4, 0); } ret(c, start_olv(arg(c, 1))); }
OS(MainGetAppData) { if (arg(c, 2)) wr32(arg(c, 2), 0); ret(c, arg(c, 1) ? NO_DATA : NO_POINTER); }

// What was downloaded
OS(DownloadedTopicData) { const uint32_t p = self(c, PARAM); if (p) { wr32(p, 0); wr32(p + 4, 0); } ret(c, p); }
OS(GetFeeling) { const int v = (int8_t)r8(c, arg(c, 0) + 0x30); ret(c, v >= 6 ? 0 : (uint32_t)v); }
OS(GetPostDate) { ret64(c, rd64(arg(c, 0) + 0x28)); }
OS(GetMiiData) {
  const uint32_t p = arg(c, 0), to = arg(c, 1);
  if (!(rd32(p) & 0x10)) { ret(c, NO_DATA); return; }
  if (!to) { ret(c, NO_POINTER); return; }
  copy(c, to, p + 0xAA80, 96); ret(c, OLV_OK);
}
OS(GetBodyMemo) {
  if (!arg(c, 1)) { ret(c, NO_POINTER); return; }
  if (arg(c, 3) < 0x2582C) { ret(c, BAD_SIZE); return; }
  if (rd32(arg(c, 0)) & 2) stop(c, "a Miiverse drawing, which nothing can have downloaded");
  ret(c, NO_DATA);
}
OS(DownloadPostDataListParam) { const uint32_t p = self(c, PARAM); if (p) fill(c, p, 0, PARAM); ret(c, p); }
OS(SetLanguageId) { w8(c, arg(c, 0) + 0x38, arg(c, 1)); w8(c, arg(c, 0) + 0x39, 1); ret(c, OLV_OK); }
OS(SetPostDate) { wr64(arg(c, 0) + 0x8B0, arg64(c, 2)); ret(c, OLV_OK); }
OS(SetPostDataMaxNum) { if (!arg(c, 1)) ret(c, BAD_PARAMETER); else set32<0x3C>(c, nullptr); }
OS(DownloadOtherListParam) { const uint32_t p = self(c, PARAM); if (p) fill(c, p, 0, 0x40); ret(c, p); }   // comments, messages. Nothing uses the rest
OS(DownloadCommunityDataListParam) {
  const uint32_t p = self(c, PARAM);
  if (p) { for (uint32_t k = 0; k < 3; ++k) wr32(p + k * 4, 0); for (uint32_t k = 0; k < 20; ++k) wr32(p + 12 + k * 4, ~1u); }
  ret(c, p);
}
OS(SetCommunityDataMaxNum) {
  const uint32_t p = arg(c, 0), n = arg(c, 1); uint32_t asked = 0;
  for (uint32_t k = 0; k < 20; ++k) asked += rd32(p + 12 + k * 4) != ~1u;
  if (!n || asked > n) { ret(c, BAD_PARAMETER); return; }
  wr32(p + 8, n); ret(c, OLV_OK);
}

// What was sent
OS(UploadedData) {
  const uint32_t p = self(c, UPLOADED_SIZE);
  if (p) { for (uint32_t k : {0u, 0x224u, 0xA228u, 0xA62Cu, 0xA634u, 0xA638u}) wr32(p + k, 0); w8(c, p + 4, 0); w8(c, p + 0xA630, 0); wr32(p + 0xC004, vtable(UPLOADED)); }
  ret(c, p);
}
OS(GetCommonData) {
  const uint32_t p = arg(c, 0), kind = arg(c, 1), to = arg(c, 2), size = arg(c, 3), n = std::min({arg(c, 4), rd32(p + 0xA638), 0x1000u});
  if (!rd32(p + 0xA638)) { ret(c, NO_DATA); return; }
  if (!to) { ret(c, NO_POINTER); return; }
  if (!arg(c, 4)) { ret(c, BAD_SIZE); return; }
  copy(c, to, p + 0xA63C, n);
  if (kind) wr32(kind, rd32(p + 0xA634));
  if (size) wr32(size, n);
  ret(c, OLV_OK);
}
OS(UploadedCommunityData) { const uint32_t p = self(c, COMMUNITY); if (p) for (uint32_t k : {0u, 4u, 8u, 0x10Cu, 0x310u, 0x714u, 0x10744u}) wr32(p + k, 0); ret(c, p); }

// What the game would like to send. The console's own order is known only for communities
OS(UploadCommunityDataParam) { const uint32_t p = self(c, PARAM); if (p) fill(c, p, 0, 0x914); ret(c, p); }
OS(SetTitleText) {
  const uint32_t to = arg(c, 0) + 0x14, from = arg(c, 1), n = from ? wide_length(c, from, 128) : 0;
  if (n > 127) { ret(c, BAD_SIZE); return; }
  fill(c, to, 0, 256); if (n) copy(c, to, from, n * 2);
  ret(c, OLV_OK);
}
OS(UploadFavoriteToCommunityDataParam) { const uint32_t p = self(c, SMALL_PARAM); if (p) { wr32(p, 0); wr32(p + 4, 0); } ret(c, p); }
// Ours. The game keeps the data itself until it is sent, and it never is, so of texts only the length is kept
enum Upload : uint32_t { U_FLAGS = 0, U_COMMUNITY = 4, U_PID = 8, U_WORK = 0x0C, U_MAX_TEXT = 0x14, U_TEXT = 0x18, U_MEMO = 0x1C, U_APP = 0x24, U_IMAGE = 0x2C, U_IMAGE_2 = 0x34, U_COMMON = 0x3C, U_SIZE = 0x48 };
// Keep per-type counts outside caller-sized objects. The offline model
// counts successful additions of the same common-data type. No payload
// is sent, and the remote service's limits have not been verified.
constexpr uint32_t TYPES = TASKS + MAX_TASKS * TASK_STEP, TYPE_STEP = 12;
static void forget_types(uint32_t object) {
  if (!object) return;
  for (uint32_t a = TYPES; a + TYPE_STEP <= ONLINE + ONLINE_SIZE; a += TYPE_STEP)
    if (rd32(a) == object) wr32(a, 0);
}
static uint32_t data_type(uint32_t object, uint32_t type, bool create) {
  uint32_t free_at = 0;
  if (!object) return 0;
  for (uint32_t a = TYPES; a + TYPE_STEP <= ONLINE + ONLINE_SIZE; a += TYPE_STEP) {
    const uint32_t owner = rd32(a);
    if (owner == object && rd32(a + 4) == type) return a + 8;
    if (!owner && !free_at) free_at = a;
  }
  if (!create || !free_at) return 0;
  wr32(free_at, object); wr32(free_at + 4, type); wr32(free_at + 8, 0);
  return free_at + 8;
}
OS(UploadParam) {
  const uint32_t p = self(c, PARAM);
  if (p) { forget_types(p); fill(c, p, 0, U_SIZE); }
  ret(c, p);
}
OS(UploadDestructor) { forget_types(arg(c, 0)); destroy(c, nullptr); }
OS(GetDataTypeNum) {
  const uint32_t at = data_type(arg(c, 0), arg(c, 1), false);
  ret(c, at ? rd32(at) : 0);
}
static void keep(uint32_t at, uint32_t data, uint32_t size) { wr32(at, data); wr32(at + 4, data ? size : 0); }
OS(SetAppData) { if (arg(c, 1) && arg(c, 2) - 1 >= 0x400) { ret(c, BAD_SIZE); return; } keep(arg(c, 0) + U_APP, arg(c, 1), arg(c, 2)); ret(c, OLV_OK); }
OS(SetBodyText) { const uint32_t n = arg(c, 1) ? wide_length(c, arg(c, 1), 256) : 0; if (n > 255) { ret(c, BAD_SIZE); return; } wr32(arg(c, 0) + U_TEXT, n); ret(c, OLV_OK); }
OS(SetBodyMemo) {                                        // a TGA picture of 320 x 120, 32 bits
  static const uint8_t header[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x40, 1, 120, 0, 32, 8};
  const uint32_t from = arg(c, 1);
  if (from && arg(c, 2) - 0x25812 >= 0x1B) { ret(c, BAD_SIZE); return; }
  if (from) for (uint32_t k = 0; k < 18; ++k) if (r8(c, from + k) != header[k]) { ret(c, BAD_DATA); return; }
  keep(arg(c, 0) + U_MEMO, from, arg(c, 2)); ret(c, OLV_OK);
}
OS(SetExternalImageData) { if (arg(c, 1) && !arg(c, 2)) { ret(c, BAD_SIZE); return; } keep(arg(c, 0) + U_IMAGE, arg(c, 1), arg(c, 2)); keep(arg(c, 0) + U_IMAGE_2, 0, 0); ret(c, OLV_OK); }
OS(SetExternalImageData2) {                              // two pictures, each with its size
  if ((arg(c, 1) && !arg(c, 2)) || (arg(c, 3) && !arg(c, 4))) { ret(c, BAD_SIZE); return; }
  keep(arg(c, 0) + U_IMAGE, arg(c, 1), arg(c, 2)); keep(arg(c, 0) + U_IMAGE_2, arg(c, 3), arg(c, 4)); ret(c, OLV_OK);
}
OS(AddCommonData) {
  if (!arg(c, 2)) { ret(c, NO_POINTER); return; }
  if (arg(c, 3) - 1 >= 0x1000) { ret(c, BAD_SIZE); return; }
  const uint32_t at = data_type(arg(c, 0), arg(c, 1), true);
  if (!at || rd32(at) == ~0u) { ret(c, BAD_SIZE); return; }
  wr32(at, rd32(at) + 1);
  wr32(arg(c, 0) + U_COMMON, arg(c, 1)); keep(arg(c, 0) + U_COMMON + 4, arg(c, 2), arg(c, 3)); ret(c, OLV_OK);
}
// Ours: {flags, post} and {flags, community, person, post}
OS(UploadEmpathyToPostDataParam) { const uint32_t p = self(c, SMALL_PARAM); if (p) fill(c, p, 0, 0x24); ret(c, p); }
OS(StartPortalAppParam) { const uint32_t p = self(c, PARAM); if (p) fill(c, p, 0, 0x2C); ret(c, p); }

#define OLV(name, cls, args, fn) {#name "__Q3_2nn3olv" #cls args, fn}
#define NEW(cls, fn) {"__ct__Q3_2nn3olv" #cls "Fv", fn}
#define ALONE(name) "__Q2_2nn3olvF" name
static const Entry olv_list[] = {
  {"Initialize" ALONE("PCQ3_2nn3olv15InitializeParam"), OlvInitialize}, {"Initialize" ALONE("PQ3_2nn3olv12MainAppParamPCQ3_2nn3olv15InitializeParam"), OlvInitializeMain},
  {"Finalize" ALONE("v"), OlvFinalize}, {"Cancel" ALONE("v"), OlvCancel}, {"SwitchToOnlineMode" ALONE("v"), SwitchToOnlineMode}, {"GetErrorCode" ALONE("RCQ2_2nn6Result"), GetErrorCode},
  {"DownloadCommunityDataList" ALONE("PQ3_2nn3olv23DownloadedCommunityDataPUiUiPCQ3_2nn3olv30DownloadCommunityDataListParam"), DownloadCommunityDataList},
  {"DownloadPostDataList" ALONE("PQ3_2nn3olv19DownloadedTopicDataPQ3_2nn3olv18DownloadedPostDataPUiUiPCQ3_2nn3olv25DownloadPostDataListParam"), DownloadPostDataList},
  {"StartPortalApp" ALONE("PCQ3_2nn3olv19StartPortalAppParam"), needs_network},
  {"UploadCommunityData" ALONE("PQ3_2nn3olv21UploadedCommunityDataPCQ3_2nn3olv24UploadCommunityDataParam"), needs_network},
  {"UploadDirectMessageDataByPostApp" ALONE("PCQ3_2nn3olv37UploadDirectMessageDataByPostAppParam"), needs_network},
  {"UploadDirectMessageData" ALONE("PQ3_2nn3olv25UploadedDirectMessageDataPCQ3_2nn3olv28UploadDirectMessageDataParam"), needs_network},
  {"UploadEmpathyToPostData" ALONE("PCQ3_2nn3olv28UploadEmpathyToPostDataParam"), needs_network}, {"UploadFavoriteToCommunityData" ALONE("PCQ3_2nn3olv34UploadFavoriteToCommunityDataParam"), needs_network},
  {"UploadPostDataByPostApp" ALONE("PCQ3_2nn3olv28UploadPostDataByPostAppParam"), needs_network}, {"GetResultByPostApp" ALONE("v"), post_result},
  {"GetResultWithUploadedCommentDataByPostApp" ALONE("PQ3_2nn3olv19UploadedCommentData"), post_result}, {"GetResultWithUploadedDirectMessageDataByPostApp" ALONE("PQ3_2nn3olv25UploadedDirectMessageData"), post_result},
  {"GetResultWithUploadedPostDataByPostApp" ALONE("PQ3_2nn3olv16UploadedPostData"), post_result},

  NEW(15InitializeParam, InitializeParam), OLV(SetFlags, 15InitializeParam, "FUi", set32<0>), OLV(SetWork, 15InitializeParam, "FPUcUi", (set_buffer<8, 0x10000, BAD_SIZE>)), OLV(SetSysArgs, 15InitializeParam, "FPCvUi", SetSysArgs),
  NEW(12MainAppParam, MainAppParam), OLV(TestFlags, 12MainAppParam, "CFUi", test_flags), OLV(GetPostId, 12MainAppParam, "CFv", place<4>), OLV(GetAppData, 12MainAppParam, "CFPUcPUiUi", MainGetAppData),
  NEW(19StartPortalAppParam, StartPortalAppParam), OLV(SetFlags, 19StartPortalAppParam, "FUi", set32<0>), OLV(SetCommunityId, 19StartPortalAppParam, "FUi", set_community<4>),
  OLV(SetUserPid, 19StartPortalAppParam, "FUi", set32<8>), OLV(SetPostId, 19StartPortalAppParam, "FPCc", set_post<12>),

  NEW(19DownloadedTopicData, DownloadedTopicData), OLV(TestFlags, 18DownloadedDataBase, "CFUi", test_flags), OLV(GetUserPid, 18DownloadedDataBase, "CFv", get32<4>), OLV(GetPostDate, 18DownloadedDataBase, "CFv", GetPostDate),
  OLV(GetFeeling, 18DownloadedDataBase, "CFv", GetFeeling), OLV(GetLanguageId, 18DownloadedDataBase, "CFv", get8<0x39>), OLV(GetCountryId, 18DownloadedDataBase, "CFv", get8<0x3A>),
  OLV(GetMiiData, 18DownloadedDataBase, "CFP12FFLStoreData", GetMiiData), OLV(GetBodyText, 18DownloadedDataBase, "CFPwUi", (get_text<0x3C, 1>)), OLV(GetBodyMemo, 18DownloadedDataBase, "CFPUcPUiUi", GetBodyMemo),
  OLV(GetAppData, 18DownloadedDataBase, "CFPUcPUiUi", (get_app_data<0xA374, 0x40, false>)), OLV(GetPostId, 18DownloadedPostData, "CFv", place<8>), OLV(GetCommunityId, 18DownloadedPostData, "CFv", get32<0xC008>),
  OLV(GetEmpathyCount, 18DownloadedPostData, "CFv", get32<0xC00C>), OLV(GetCommentCount, 18DownloadedPostData, "CFv", get32<0xC010>), OLV(TestFlags, 23DownloadedCommunityData, "CFUi", test_flags),
  OLV(GetCommunityId, 23DownloadedCommunityData, "CFv", get32<4>), OLV(GetOwnerPid, 23DownloadedCommunityData, "CFv", get32<8>), OLV(GetTitleText, 23DownloadedCommunityData, "CFPwUi", (get_text<0x0C, 1>)),
  OLV(GetDescriptionText, 23DownloadedCommunityData, "CFPwUi", (get_text<0x110, 2>)), OLV(GetAppData, 23DownloadedCommunityData, "CFPUcPUiUi", (get_app_data<0x314, 4, true>)),

  NEW(25DownloadPostDataListParam, DownloadPostDataListParam), OLV(SetFlags, 25DownloadPostDataListParam, "FUi", set32<0>), OLV(SetCommunityId, 25DownloadPostDataListParam, "FUi", set32<4>),
  OLV(SetLanguageId, 25DownloadPostDataListParam, "FUc", SetLanguageId), OLV(SetPostDataMaxNum, 25DownloadPostDataListParam, "FUi", SetPostDataMaxNum), OLV(SetPostDate, 25DownloadPostDataListParam, "FL", SetPostDate),
  OLV(SetBodyTextMaxLength, 25DownloadPostDataListParam, "FUi", set_max_text<0x8C0>), NEW(28DownloadCommentDataListParam, DownloadOtherListParam), NEW(34DownloadDirectMessageDataListParam, DownloadOtherListParam),
  NEW(30DownloadCommunityDataListParam, DownloadCommunityDataListParam), OLV(SetFlags, 30DownloadCommunityDataListParam, "FUi", set32<0>), OLV(SetCommunityDataMaxNum, 30DownloadCommunityDataListParam, "FUi", SetCommunityDataMaxNum),

  NEW(16UploadedPostData, UploadedData), NEW(19UploadedCommentData, UploadedData), NEW(25UploadedDirectMessageData, UploadedData), {"__dt__Q3_2nn3olv16UploadedDataBaseFv", destroy},
  OLV(GetPostId, 16UploadedPostData, "CFv", place<4>), OLV(GetCommentId, 19UploadedCommentData, "CFv", place<4>), OLV(GetDirectMessageId, 25UploadedDirectMessageData, "CFv", place<4>),
  OLV(GetCommonData, 16UploadedDataBase, "FPUiPUcT1Ui", GetCommonData), NEW(21UploadedCommunityData, UploadedCommunityData), OLV(GetCommunityId, 21UploadedCommunityData, "CFv", get32<4>),

  NEW(24UploadCommunityDataParam, UploadCommunityDataParam), OLV(SetFlags, 24UploadCommunityDataParam, "FUi", set32<0>), OLV(SetCommunityId, 24UploadCommunityDataParam, "FUi", set_community<0x10>),
  OLV(SetTitleText, 24UploadCommunityDataParam, "FPCw", SetTitleText), NEW(34UploadFavoriteToCommunityDataParam, UploadFavoriteToCommunityDataParam),
  OLV(SetFlags, 34UploadFavoriteToCommunityDataParam, "FUi", set32<0>), OLV(SetCommunityId, 34UploadFavoriteToCommunityDataParam, "FUi", set_community<4>),
  NEW(28UploadEmpathyToPostDataParam, UploadEmpathyToPostDataParam), OLV(SetFlags, 28UploadEmpathyToPostDataParam, "FUi", set32<0>), OLV(SetPostId, 28UploadEmpathyToPostDataParam, "FPCc", set_post<4>),

  NEW(19UploadPostDataParam, UploadParam), NEW(28UploadDirectMessageDataParam, UploadParam), NEW(28UploadPostDataByPostAppParam, UploadParam), NEW(37UploadDirectMessageDataByPostAppParam, UploadParam),
  {"__dt__Q3_2nn3olv15UploadParamBaseFv", UploadDestructor}, {"__dt__Q3_2nn3olv28UploadPostDataByPostAppParamFv", UploadDestructor},
  OLV(AddCommonData, 15UploadParamBase, "FUiPCUcT1", AddCommonData), OLV(GetDataTypeNum, 15UploadParamBase, "CFUi", GetDataTypeNum),
  OLV(SetAppData, 15UploadParamBase, "FPCUcUi", SetAppData), OLV(SetBodyMemo, 15UploadParamBase, "FPCUcUi", SetBodyMemo), OLV(SetBodyText, 15UploadParamBase, "FPCw", SetBodyText),
  OLV(SetBodyTextMaxLength, 15UploadParamBase, "FUi", set_max_text<U_MAX_TEXT>), OLV(SetExternalImageData, 15UploadParamBase, "FPCUcUi", SetExternalImageData),
  OLV(SetExternalImageData, 15UploadParamBase, "FPCUcUiT1T2", SetExternalImageData2), OLV(SetCommunityId, 19UploadPostDataParam, "FUi", set_community<U_COMMUNITY>),
  OLV(SetFlags, 28UploadDirectMessageDataParam, "FUi", set32<U_FLAGS>), OLV(SetUserPid, 28UploadDirectMessageDataParam, "FUi", set32<U_PID>), OLV(SetFlags, 28UploadPostDataByPostAppParam, "FUi", set32<U_FLAGS>),
  OLV(SetBodyTextMaxLength, 28UploadPostDataByPostAppParam, "FUi", set_max_text<U_MAX_TEXT>), OLV(SetWork, 28UploadPostDataByPostAppParam, "FPUcUi", (set_buffer<U_WORK, 1, BAD_SIZE>)),
  OLV(SetUserPid, 37UploadDirectMessageDataByPostAppParam, "FUi", set32<U_PID>), OLV(SetWork, 37UploadDirectMessageDataByPostAppParam, "FPUcUi", (set_buffer<U_WORK, 1, BAD_SIZE>))};
const Module olv_module = {"nn_olv2", olv_list, sizeof olv_list / sizeof *olv_list};

// ---- background downloads ----
constexpr uint32_t BOSS_OK = 0x00200080, INVALID = 0xC0203780, NOT_REGISTERED = 0xA021F900, NO_FILE = 0xA021FB00, NOT_DONE = 0xA0220300, FULL = 0xA0220D00, NOT_CONNECTED = 0xA0223A00;
OS(BossInitialize) { wr32(BOSS_USERS, rd32(BOSS_USERS) + 1); ret(c, 0); }
OS(BossFinalize) { (void)c; if (const uint32_t n = rd32(BOSS_USERS)) wr32(BOSS_USERS, n - 1); }

// Settings of a task: 0x1004 bytes, the vtable last
static uint32_t setting(Context& c, uint32_t size, Kind k) {
  const uint32_t p = self(c, size);
  if (!p) return 0;
  fill(c, p, 0, 0x1000);
  w8(c, p + 0x2A, 125); wr32(p + 0x30, 28800); wr32(p + 0x3C, 90 * 24 * 3600); wr32(p + 0x18C, 120);       // priority, every 8 hours, for 90 days, 2 minutes to answer
  wr32(p + 0x1000, vtable(k));
  return p;
}
OS(NbdlTaskSetting) { ret(c, setting(c, 0x1004, NBDL)); }
OS(DataStoreDownloadSetting) { ret(c, setting(c, 0x1004, DATA_STORE)); }
OS(PlayReportSetting) { const uint32_t p = setting(c, 0x1220, PLAY_REPORT); if (p) fill(c, p + 0x1004, 0, 0x21C); ret(c, p); }
static void set_type(Context& c, uint32_t p, uint32_t type) { ppc::st16(c, ppc::g_memory, p + 0x28, (uint16_t)type); }
OS(NbdlInitialize) {
  const uint32_t p = arg(c, 0), code = arg(c, 1), folder = arg(c, 4); const uint64_t limit = arg64(c, 2);
  if (!code || length(c, code, 32) == 32 || (folder && length(c, folder, 8) == 8)) { ret(c, INVALID); return; }
  put_text(c, p + 0x7C0, code, 32); if (folder) put_text(c, p + 0x7E0, folder, 8);
  wr64(p + 0x7F0, limit); set_type(c, p, 2); ret(c, BOSS_OK);
}
OS(DataStoreDownloadInitialize) { set_type(c, arg(c, 0), 8); ret(c, BOSS_OK); }            // what to download is not kept: it never will be
OS(PlayReportInitialize) {
  const uint32_t p = arg(c, 0), buffer = arg(c, 1), size = arg(c, 2);
  if (!buffer || !size || size > 0x19000) return;
  w8(c, buffer, 0); set_type(c, p, 6);
  w8(c, p + 0x2B, r8(c, p + 0x2B) | 3); w8(c, p + 0x2C, r8(c, p + 0x2C) | 10); wr32(p + 0x7C0, rd32(p + 0x7C0) | 2);
  wr32(p + 0x1210, buffer); wr32(p + 0x1214, size); wr32(p + 0x1218, 0); wr32(p + 0x121C, 0);
  for (uint32_t k = 0; k < 3; ++k) if (!r8(c, p + 0x188 + k)) { w8(c, p + 0x188 + k, 102); break; }        // which certificates
  w8(c, p + 0x41, 1);
}
OS(PlayReportSet) { ret(c, arg(c, 1) != 0 && rd32(arg(c, 0) + 0x1210) != 0); }             // the report is never sent, so the values are not kept

// Tasks. {account, 0, name, title, vtable}
OS(TaskID) { const uint32_t p = self(c, 8); if (p) w8(c, p, 0); ret(c, p); }
static bool same_name(Context& c, uint32_t a, uint32_t b) { for (uint32_t k = 0; k < 8; ++k) { const uint32_t x = r8(c, a + k); if (x != r8(c, b + k)) return false; if (!x) break; } return true; }
OS(TaskIDEqual) { ret(c, same_name(c, arg(c, 0), arg(c, 1))); }
OS(Task) { const uint32_t p = self(c, 0x20); if (p) { fill(c, p, 0, 0x20); wr32(p + 0x18, vtable(TASK)); } ret(c, p); }
OS(TaskInitialize) {
  const uint32_t p = arg(c, 0), name = arg(c, 1);
  if (!name || length(c, name, 8) == 8) { ret(c, INVALID); return; }
  wr32(p, 0); put_text(c, p + 8, name, 8); ret(c, BOSS_OK);
}
static uint32_t account_of(uint32_t a) { return a ? a : ACCOUNT; }
static uint32_t registered(Context& c, uint32_t task) {
  for (uint32_t i = 0; i < MAX_TASKS; ++i) if (const uint32_t t = TASKS + i * TASK_STEP; rd32(t) && rd32(t + 4) == account_of(rd32(task)) && same_name(c, t + 8, task + 8)) return t;
  return 0;
}
static uint32_t enter(Context& c, uint32_t task, uint32_t settings) {
  if (!settings) return INVALID;
  if (registered(c, task)) return BOSS_OK;               // the first settings stay
  for (uint32_t i = 0; i < MAX_TASKS; ++i) if (const uint32_t t = TASKS + i * TASK_STEP; !rd32(t)) {
    wr32(t, 1); wr32(t + 4, account_of(rd32(task))); fill(c, t + 8, 0, 8); put_text(c, t + 8, task + 8, 8); wr32(t + 16, 0);
    return BOSS_OK;
  }
  return FULL;
}
static uint32_t run(Context& c, uint32_t task) {         // it runs, finds no network and is done, all at once
  const uint32_t t = registered(c, task);
  if (t) wr32(t + 16, rd32(t + 16) + 1);
  return t ? BOSS_OK : NOT_REGISTERED;
}
OS(Register) { ret(c, enter(c, arg(c, 0), arg(c, 1))); }
OS(RegisterForImmediateRun) { const uint32_t p = arg(c, 0), r = enter(c, p, arg(c, 1)); ret(c, r == BOSS_OK ? run(c, p) : r); }
OS(Unregister) { const uint32_t t = registered(c, arg(c, 0)); if (t) wr32(t, 0); ret(c, t ? BOSS_OK : NOT_REGISTERED); }
OS(IsRegistered) { ret(c, registered(c, arg(c, 0)) != 0); }
OS(Run) { ret(c, arg(c, 1) & 0xFF ? NOT_CONNECTED : run(c, arg(c, 0))); }                  // true: now, in front of the player
OS(StartScheduling) { ret(c, run(c, arg(c, 0))); }       // also without "at once": it would fail later in the same way
OS(if_registered) { ret(c, registered(c, arg(c, 0)) ? BOSS_OK : NOT_REGISTERED); }         // stop, change the times: nothing left to change
OS(Wait) { const uint32_t t = registered(c, arg(c, 0)); ret(c, t && rd32(t + 16)); }       // true: done. A task that never ran will not run while we wait
OS(GetResult) {
  // The console may hand the result over in memory: then its address comes first. The task's vtable tells which one is the task
  const bool memory = rd32(arg(c, 0) + 0x18) != vtable(TASK) && arg(c, 1) && rd32(arg(c, 1) + 0x18) == vtable(TASK);
  const uint32_t t = registered(c, arg(c, memory)), times = arg(c, memory ? 2 : 1), r = !t ? NOT_REGISTERED : rd32(t + 16) ? NOT_CONNECTED : NOT_DONE;
  if (times) wr32(times, t ? rd32(t + 16) : 0);
  if (memory) wr32(arg(c, 0), r); else ret(c, r);
}
OS(GetTaskIdList) {                                      // list, room, how many, then an account (80000000 and up) and where to start, in either order
  const uint32_t to = arg(c, 0), room = arg(c, 1), count = arg(c, 2); uint32_t account = 0, skip = 0, n = 0;
  for (int k = 3; k < 5; ++k) if (arg(c, k) >> 31) account = arg(c, k); else skip += arg(c, k);
  for (uint32_t i = 0; i < MAX_TASKS && to && n < room; ++i) if (const uint32_t t = TASKS + i * TASK_STEP; rd32(t) && rd32(t + 4) == account_of(account)) { if (skip) --skip; else copy(c, to + n++ * 8, t + 8, 8); }
  if (count) wr32(count, n);
  ret(c, BOSS_OK);
}
OS(TaskResult) { const uint32_t p = self(c, 4); if (p) wr32(p, 0); ret(c, p); }
OS(TaskResultOf) { const uint32_t from = arg(c, 1), p = self(c, 4); if (p) wr32(p, rd32(from)); ret(c, p); }                 // objects given by value arrive as an address
OS(TaskResultAssign) { wr32(arg(c, 0), rd32(arg(c, 1))); }
OS(IsSuccess) { ret(c, rd32(arg(c, 0)) >> 31 ^ 1); }
// BOSS has task + subtask error mappings, unlike ordinary nn::Result
// codes. Our offline driver has no subtask detail. Use the general
// 104-9999 diagnostic on failure, never invent a detailed network cause.
OS(TaskErrorCode) { ret(c, rd32(arg(c, 0)) >> 31 ? 1049999u : 0); }

OS(Title) { const uint32_t p = self(c, 0x18); if (p) { fill(c, p, 0, 0x18); wr32(p + 0x10, vtable(TITLE)); } ret(c, p); }
OS(GetOptoutFlag) { ret(c, rd32(OPT_OUT)); }
OS(SetOptoutFlag) { wr32(OPT_OUT, (arg(c, 1) & 0xFF) != 0); ret(c, BOSS_OK); }

// Storage: {account, kind, 3 bytes, folder (8), title at 18, vtable at 20}. Nothing was ever downloaded, so all are empty
static void make_storage(Context& c, uint32_t p) { fill(c, p, 0, 0x28); wr32(p + 0x20, vtable(STORAGE)); }
OS(Storage) { const uint32_t p = self(c, 0x28); if (p) make_storage(c, p); ret(c, p); }
OS(storage_dt) { if (arg(c, 0)) fill(c, arg(c, 0), 0, 0x28); destroy(c, nullptr); }
OS(StorageInitialize) {
  const uint32_t p = arg(c, 0), name = arg(c, 1);
  if (!name) { ret(c, INVALID); return; }
  wr32(p, 0); wr32(p + 4, arg(c, 2)); put_text(c, p + 0x0B, name, 8); wr64(p + 0x18, 0); ret(c, BOSS_OK);
}
OS(GetDataList) { if (arg(c, 3)) wr32(arg(c, 3), 0); ret(c, BOSS_OK); }
OS(DataName) { const uint32_t p = self(c, 32); if (p) fill(c, p, 0, 32); ret(c, p); }
// A file: {name (32), storage, position at 48, vtable at 50}
OS(NsData) { const uint32_t p = self(c, 0x58); if (p) { fill(c, p, 0, 0x58); make_storage(c, p + 0x20); wr32(p + 0x50, vtable(NS_DATA)); } ret(c, p); }
OS(NsDataInitialize) {
  const uint32_t p = arg(c, 0), storage = arg(c, 1), name = arg(c, 2);
  if (!name && rd32(storage + 4) != 1) { ret(c, INVALID); return; }
  copy(c, p + 0x20, storage, 0x28);
  if (name) put_text(c, p, name, 32); else for (uint32_t k = 0; k < 15; ++k) w8(c, p + k, (uint8_t)"rawcontent.dat"[k]);
  wr64(p + 0x48, 0); ret(c, BOSS_OK);
}
OS(Seek) {                                               // from the start, from here, from the end of an empty file
  const uint32_t p = arg(c, 0), from = arg(c, 4);
  if (from > 2) { ret(c, INVALID); return; }
  wr64(p + 0x48, (from == 1 ? rd64(p + 0x48) : 0) + arg64(c, 2)); ret(c, BOSS_OK);
}
OS(NsDataRead) { if (arg(c, 1)) wr64(arg(c, 1), 0); ret(c, NO_FILE); }
OS(no_file) { ret(c, NO_FILE); }

#define BOSS(name, cls, args, fn) {#name "__Q3_2nn4boss" #cls args, fn}
#define BOSS_NEW(cls, fn) {"__ct__Q3_2nn4boss" #cls "Fv", fn}
#define BOSS_DT(cls, fn) {"__dt__Q3_2nn4boss" #cls "Fv", fn}
static const Entry boss_list[] = {
  {"Initialize__Q2_2nn4bossFv", BossInitialize}, {"Finalize__Q2_2nn4bossFv", BossFinalize}, {"GetTaskIdList__Q2_2nn4bossFPQ3_2nn4boss6TaskIDUiPUiN22", GetTaskIdList},
  BOSS_NEW(15NbdlTaskSetting, NbdlTaskSetting), BOSS_DT(15NbdlTaskSetting, destroy), BOSS(Initialize, 15NbdlTaskSetting, "FPCcLT1", NbdlInitialize),
  BOSS_NEW(17PlayReportSetting, PlayReportSetting), BOSS_DT(17PlayReportSetting, destroy), BOSS(Initialize, 17PlayReportSetting, "FPvUi", PlayReportInitialize), BOSS(Set, 17PlayReportSetting, "FPCcUi", PlayReportSet),
  BOSS_NEW(24DataStoreDownloadSetting, DataStoreDownloadSetting), BOSS_DT(24DataStoreDownloadSetting, destroy), BOSS(Initialize, 24DataStoreDownloadSetting, "FUiPCwT1ULbT5PCc", DataStoreDownloadInitialize),
  BOSS_NEW(6TaskID, TaskID), BOSS(__eq, 6TaskID, "CFPCc", TaskIDEqual), BOSS_NEW(4Task, Task), BOSS_DT(4Task, destroy), BOSS(Initialize, 4Task, "FPCc", TaskInitialize),
  BOSS(Register, 4Task, "FRQ3_2nn4boss11TaskSetting", Register), BOSS(RegisterForImmediateRun, 4Task, "FRCQ3_2nn4boss11TaskSetting", RegisterForImmediateRun), BOSS(Unregister, 4Task, "Fv", Unregister),
  BOSS(IsRegistered, 4Task, "CFv", IsRegistered), BOSS(Run, 4Task, "Fb", Run), BOSS(StartScheduling, 4Task, "Fb", StartScheduling), BOSS(StopScheduling, 4Task, "Fv", if_registered),
  BOSS(UpdateIntervalSec, 4Task, "FUi", if_registered), BOSS(UpdateLifeTimeSec, 4Task, "FL", if_registered), BOSS(Wait, 4Task, "FQ3_2nn4boss13TaskWaitState", Wait),
  BOSS(Wait, 4Task, "FUiQ3_2nn4boss13TaskWaitState", Wait), BOSS(GetResult, 4Task, "CFPUi", GetResult),
  BOSS_NEW(10TaskResult, TaskResult), {"__ct__Q3_2nn4boss10TaskResultFQ2_2nn6Result", TaskResultOf}, BOSS(__as, 10TaskResult, "FQ3_2nn4boss10TaskResult", TaskResultAssign),
  BOSS(IsSuccess, 10TaskResult, "CFv", IsSuccess), BOSS(GetValue, 10TaskResult, "CFv", get32<0>),
  BOSS(ErrorCode, 10TaskResult, "CFv", TaskErrorCode),
  BOSS_NEW(5Title, Title), BOSS_DT(5Title, destroy), BOSS(GetOptoutFlag, 5Title, "CFv", GetOptoutFlag), BOSS(SetOptoutFlag, 5Title, "Fb", SetOptoutFlag),
  BOSS_NEW(7Storage, Storage), BOSS_DT(7Storage, storage_dt), BOSS(Initialize, 7Storage, "FPCcQ3_2nn4boss11StorageKind", StorageInitialize), BOSS(GetDataList, 7Storage, "CFPQ3_2nn4boss8DataNameUiPUiT2", GetDataList),
  BOSS_NEW(8DataName, DataName), BOSS_NEW(6NsData, NsData), BOSS_DT(6NsData, destroy), BOSS(Initialize, 6NsData, "FRCQ3_2nn4boss7StoragePCc", NsDataInitialize), BOSS(Seek, 6NsData, "FLQ3_2nn4boss12PositionBase", Seek),
  BOSS(Read, 6NsData, "FPLPvUi", NsDataRead), BOSS(GetSize, 6NsData, "CFv", zero64), BOSS(GetCreatedTime, 6NsData, "CFv", zero64), BOSS(GetReadFlag, 6NsData, "CFv", zero), BOSS(SetReadFlag, 6NsData, "Fb", no_file), BOSS(Delete, 6NsData, "Fv", no_file),
  // Also a file with a name and a storage, so built as one
  {"__ct__Q4_2nn4boss9datastore13DataStoreDataFv", NsData}, {"__dt__Q4_2nn4boss9datastore13DataStoreDataFv", destroy}, {"Initialize__Q4_2nn4boss9datastore13DataStoreDataFRCQ3_2nn4boss7StoragePCc", NsDataInitialize},
  {"GetAttributes__Q4_2nn4boss9datastore13DataStoreDataCFPQ4_2nn4boss9datastore14DataAttributes", no_file}};
const Module boss_module = {"nn_boss", boss_list, sizeof boss_list / sizeof *boss_list};
void register_online_callbacks() {
  native(destroy);
  native(storage_dt);
  native(before_register);
  native(after_register);
}
}  // namespace os
