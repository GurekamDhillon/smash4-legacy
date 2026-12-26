// Accounts, friends, sockets, downloads, amiibo and local wireless, on a console that is offline: one player account
// without a Nintendo Network ID. Nothing here talks to a real network. SPDX-License-Identifier: GPL-3.0-or-later
//
// Asking for a connection fails the way the console says "no connection". A call that promises to answer later does
// answer, with a failure, so the game never waits forever. "Guess" marks what no public source tells us.
#include "os.h"

namespace os {
#define OS(name) static void name(Context& c, uint8_t*)
constexpr uint32_t NET = OS_AREA + 0x92000;              // ours up to OS_AREA + 0x98000
constexpr uint32_t ACT_USERS = NET, FP_USERS = NET + 4, FP_HANDLER = NET + 8;            // the handler: function, its argument, which news
constexpr uint32_t NDM_USERS = NET + 0x14, PAUSED = NET + 0x18, NFP_STATE = NET + 0x1C, TEMP_MADE = NET + 0x20;
constexpr uint32_t SOCKETS_READY = NET + 0x28, NSSL_OPEN = NET + 0x2C;                   // one bit per context
constexpr uint32_t CURL_USERS = NET + 0x30, CURL_MALLOC = NET + 0x34, CURL_FREE = NET + 0x38, CURL_STRDUP = NET + 0x3C, CURL_CALLOC = NET + 0x40;   // 0: the default heap
constexpr uint32_t ANSWER = NET + 0x48, ADDRESS_TEXT = NET + 0x50, UDS_SPACE = NET + 0x60, NSSL_GROUPS = NET + 0x80;   // 32 contexts
constexpr uint32_t TEMP_DIRS = NET + 0x160, MAX_TEMP = 8;                                // numbers of the open ones, 64 bits each
constexpr uint32_t CALLS = NET + 0x200, MAX_CALLS = 64, CALL_SIZE = 24;                  // {function, argument, result, 0, when}
constexpr uint32_t NET_THREAD = NET + 0x1000, NET_STACK = NET + 0x6000, NET_STACK_SIZE = 0x4000;
constexpr uint64_t ANSWER_TICKS = sched::TICKS_PER_SECOND / 100;                         // how long a failure takes. Any time will do

static void wr8(Context& c, uint32_t a, uint32_t v) { ppc::st8(c, ppc::g_memory, a, v); }
static uint32_t r8(Context& c, uint32_t a) { return ppc::ld8(c, ppc::g_memory, a); }
static void wr16(Context& c, uint32_t a, uint32_t v) { ppc::st16(c, ppc::g_memory, a, v); }
static uint32_t slot_arg(Context& c, int n) { return arg(c, n) & 0xFF; }

// An nn::Result: how bad, which library, and the last four digits of the code players see, such as 102-1021
enum Level : uint32_t { STATUS = 5, USAGE = 6 };
enum Library : uint32_t { LIB_COMMON = 0, LIB_ACT = 7, LIB_NDM = 11, LIB_FP = 12, LIB_AC = 13, LIB_NFP = 27 };
static constexpr uint32_t failure(Level level, Library library, uint32_t digits) { return level << 29 | library << 20 | digits << 7; }
static uint32_t player_code(uint32_t result, Library library, uint32_t prefix) {
  const uint32_t digits = (result & 0xFFFFF) >> 7;
  return prefix * 10000 + ((result >> 20 & 0x1FF) == library && digits <= 9999 ? digits : 9999);
}

OS(nothing) { (void)c; }
OS(nothing_ok) { ret(c, 0); }

// ---- calls to the game a little later, on a thread of ours ----
static void answer_later(Context& c, uint32_t fn, uint32_t argument, uint32_t result) {
  if (!fn) return;
  for (uint32_t i = 0; i < MAX_CALLS; ++i) if (const uint32_t at = CALLS + i * CALL_SIZE; !rd32(at)) {
    wr32(at, fn); wr32(at + 4, argument); wr32(at + 8, result); wr64(at + 16, sched::now() + ANSWER_TICKS);
    sched::wake_later(CALLS);
    return;
  }
  stop(c, "too many network callbacks waiting");
}
OS(answer_loop) {
  for (;;) {
    const uint32_t fn = rd32(CALLS), argument = rd32(CALLS + 4), result = rd32(CALLS + 8);
    if (!fn) { sched::wait(CALLS); continue; }
    if (const uint64_t when = rd64(CALLS + 16); when > sched::now()) { sched::sleep(when - sched::now()); continue; }
    for (uint32_t k = 0; k < (MAX_CALLS - 1) * CALL_SIZE; k += 4) wr32(CALLS + k, rd32(CALLS + CALL_SIZE + k));
    fill(c, CALLS + (MAX_CALLS - 1) * CALL_SIZE, 0, CALL_SIZE);
    wr32(ANSWER, result);                                // a Result travels as an address, like every class
    call_guest(c, fn, ANSWER, argument);
  }
}

// ---- nn_act: the account ----
constexpr uint32_t NO_SUCH_ACCOUNT = failure(STATUS, LIB_ACT, 1001), NOT_NETWORK_ACCOUNT = failure(STATUS, LIB_ACT, 1021);
constexpr uint32_t THIS_SLOT = 0xFE, EVERY_SLOT = 0xFF;
constexpr uint8_t UUID[16] = {0x53, 0x4D, 0x34, 0x4C, 0x45, 0x47, 0x41, 0x43, 0x80, 0x59, 0x50, 0x4C, 0x41, 0x59, 0x45, 0x52};        // made up. The same for everybody, so
constexpr uint8_t CONSOLE_UUID[16] = {0x53, 0x4D, 0x34, 0x4C, 0x45, 0x47, 0x41, 0x43, 0x80, 0x59, 0x43, 0x4F, 0x4E, 0x53, 0x4F, 0x4C};   // that two players online agree
constexpr char16_t NAME[11] = u"Player";
static bool ours(uint32_t slot) { return slot == 1 || slot == THIS_SLOT; }

// 96 bytes, little-endian but for the maker's numbers and the checksum
static void write_mii(Context& c, uint32_t to) {
  uint8_t m[96] = {};
  const auto put16 = [&](uint32_t at, uint32_t v) { m[at] = (uint8_t)v; m[at + 1] = (uint8_t)(v >> 8); };
  const auto put32 = [&](uint32_t at, uint32_t v) { put16(at, v); put16(at + 2, v >> 16); };
  m[0] = 3; m[1] = 1; m[3] = 4 << 4;                     // version, may be copied, made on a Wii U
  for (int i = 0; i < 8; ++i) m[4 + i] = UUID[i];        // whose console
  m[0xC] = 0xD0; m[0xF] = 1;                             // an ordinary Mii of a Wii U, the first
  for (int i = 0; i < 6; ++i) m[0x10 + i] = UUID[10 + i];
  put16(0x18, 3 << 10);                                  // shirt color
  for (uint32_t i = 0; i < 10; ++i) { put16(0x1A + i * 2, NAME[i]); put16(0x48 + i * 2, NAME[i]); }       // its name and its maker's
  m[0x2E] = m[0x2F] = 64;                                // middle height and build
  m[0x32] = 33; m[0x33] = 1;                             // hair
  put32(0x34, 2 | 4 << 9 | 3 << 13 | 4 << 16 | 2 << 21 | 12 << 25);              // eyes: which, size, squash, turn, apart, height
  put32(0x38, 6 | 1 << 5 | 4 << 8 | 3 << 12 | 6 << 16 | 2 << 21 | 10 << 25);     // eyebrows
  put16(0x3C, 1 | 4 << 5 | 9 << 9); put16(0x3E, 23 | 4 << 9 | 3 << 13); put16(0x40, 13);                  // nose, mouth
  put16(0x42, 4 << 6 | 10 << 10); put16(0x44, 4 << 7 | 10 << 11); put16(0x46, 4 << 1 | 2 << 5 | 20 << 10);   // no beard, glasses or mole
  uint32_t crc = 0;
  for (int i = 0; i < 94; ++i) { crc ^= (uint32_t)m[i] << 8; for (int b = 0; b < 8; ++b) crc = (crc << 1 ^ (crc & 0x8000 ? 0x1021 : 0)) & 0xFFFF; }
  m[94] = (uint8_t)(crc >> 8); m[95] = (uint8_t)crc;
  for (uint32_t i = 0; i < 96; ++i) wr8(c, to + i, m[i]);
}
static void write_name(Context& c, uint32_t to) { for (uint32_t i = 0; i < 11; ++i) wr16(c, to + i * 2, NAME[i]); }
static void write_uuid(Context& c, uint32_t to, uint32_t slot) {
  if (!ours(slot) && slot != EVERY_SLOT) { ret(c, NO_SUCH_ACCOUNT); return; }
  for (uint32_t i = 0; i < 16; ++i) wr8(c, to + i, slot == EVERY_SLOT ? CONSOLE_UUID[i] : UUID[i]);
  ret(c, 0);
}
OS(ActInitialize) { wr32(ACT_USERS, rd32(ACT_USERS) + 1); ret(c, 0); }
OS(ActFinalize) { if (const uint32_t n = rd32(ACT_USERS)) wr32(ACT_USERS, n - 1); ret(c, 0); }
OS(GetNumOfAccounts) { ret(c, 1); }
OS(IsSlotOccupied) { ret(c, ours(slot_arg(c, 0))); }
OS(GetSlotNo) { ret(c, 1); }
OS(GetSlotNoEx) { uint32_t same = 0; for (uint32_t i = 0; i < 16; ++i) same += r8(c, arg(c, 0) + i) == UUID[i]; ret(c, same == 16); }     // 0: nobody has it
OS(GetUuid) { write_uuid(c, arg(c, 0), THIS_SLOT); }
OS(GetUuidEx) { write_uuid(c, arg(c, 0), slot_arg(c, 1)); }
OS(GetMii) { write_mii(c, arg(c, 0)); ret(c, 0); }
OS(GetMiiEx) { if (!ours(slot_arg(c, 1))) { ret(c, NO_SUCH_ACCOUNT); return; } write_mii(c, arg(c, 0)); ret(c, 0); }
OS(GetMiiName) { write_name(c, arg(c, 0)); ret(c, 0); }
OS(GetAccountId) { wr8(c, arg(c, 0), 0); ret(c, 0); }    // the Nintendo Network ID: none, so empty
OS(no) { ret(c, 0); }                                    // questions whose answer is no, or 0
OS(GetSimpleAddressId) { ret(c, 49u << 24); }            // the country, then the state. Guess: a console from the United States
OS(GetTransferableIdEx) {                                // Guess: the number of the asking game is not mixed in; Cemu does not know how either
  if (!ours(slot_arg(c, 2))) { ret(c, NO_SUCH_ACCOUNT); return; }
  wr32(arg(c, 0), 0x02000004); wr32(arg(c, 0) + 4, (uint32_t)UUID[12] << 24 | UUID[13] << 16 | UUID[14] << 8 | UUID[15]);
  ret(c, 0);
}
OS(GetUtcOffset) { ret64(c, 0); }                        // our date has no time zone
OS(GetParentalControlSlotNoEx) { if (!ours(slot_arg(c, 1))) { ret(c, NO_SUCH_ACCOUNT); return; } wr8(c, arg(c, 0), 1); ret(c, 0); }
OS(ActGetErrorCode) { ret(c, player_code(rd32(arg(c, 0)), LIB_ACT, 102)); }
OS(AcquireNexServiceToken) { fill(c, arg(c, 0), 0, 0x25C); ret(c, NOT_NETWORK_ACCOUNT); }

// ---- nn_ac: the connection. Trying is allowed, and has failed by the time the game looks ----
constexpr uint32_t NOT_CONNECTED = failure(STATUS, LIB_AC, 500), CONNECT_CODE = 1030500;     // 103-0500 and up: not set up. Guess: which one
OS(GetConnectStatus) { if (arg(c, 0)) wr32(arg(c, 0), ~0u); ret(c, 0); }                     // -1 failed, 0 connected, 1 trying
OS(GetLastErrorCode) { if (arg(c, 0)) wr32(arg(c, 0), CONNECT_CODE); ret(c, 0); }
OS(IsApplicationConnected) { if (arg(c, 0)) wr8(c, arg(c, 0), 0); ret(c, 0); }
OS(no_address) { if (arg(c, 0)) wr32(arg(c, 0), 0); ret(c, NOT_CONNECTED); }

// ---- nn_aoc: downloadable content is not read from the .wua yet, so there is none ----
// A debug preference (void). There is no physical console storage to select.
OS(AOC_DebugRealDeviceAccess) { (void)c; }
// No console ACP service here. Never pass through an input buffer as a
// wrapped or verified record. Return ACP_RESULT_UNSUPPORTED and write nothing.
OS(acp_unsupported) { ret(c, (uint32_t)-1800); }
OS(AOC_CalculateWorkBufferSize) { const uint32_t n = arg(c, 0); ret(c, 0x80 + (n < 256 ? n : 256) * 0x61); }
OS(AOC_ListTitle) { wr32(arg(c, 0), 0); ret(c, 0); }
OS(AOC_OpenTitle) { wr8(c, arg(c, 0), 0); ret(c, ~0u); }                                     // Guess: the number. Nothing is listed, so nothing can be opened
OS(AOC_GetPurchaseInfo) { fill(c, arg(c, 0), 0, arg(c, 5) * 4); ret(c, 0); }                 // {out, title (r5 and r6), ids, count, ...}: nothing bought

// ---- nn_fp: friends. Needs a Nintendo Network ID, and the player has none ----
constexpr uint32_t FP_NOT_READY = failure(USAGE, LIB_FP, 11), FP_NO_ID = failure(STATUS, LIB_FP, 744);
static bool fp_ready(Context& c) { if (rd32(FP_USERS)) return true; ret(c, FP_NOT_READY); return false; }
static void fp_answer(Context& c, int fn) { if (fp_ready(c)) { answer_later(c, arg(c, fn), arg(c, fn + 1), FP_NO_ID); ret(c, 0); } }
static void fp_blank(Context& c, uint32_t bytes) { if (fp_ready(c)) { fill(c, arg(c, 0), 0, arg(c, 2) * bytes); ret(c, 0); } }      // about people who are no friends
OS(FpInitialize) { wr32(FP_USERS, rd32(FP_USERS) + 1); ret(c, 0); }
OS(FpFinalize) { if (const uint32_t n = rd32(FP_USERS)) { wr32(FP_USERS, n - 1); if (n == 1) fill(c, FP_HANDLER, 0, 12); } ret(c, 0); }
OS(FpIsInitialized) { ret(c, rd32(FP_USERS) != 0); }
OS(fp_async0) { fp_answer(c, 0); }                       // LoginAsync, RegisterAccountAsync: {function, argument}
OS(AddBlackListAsync) { fp_answer(c, 1); }
OS(AddFriendRequestAsync) { fp_answer(c, 5); }
OS(fp_list) { if (fp_ready(c)) { wr32(arg(c, 1), 0); ret(c, 0); } }                          // {numbers, how many (out), first, most}
OS(GetFriendMii) { fp_blank(c, 96); }
OS(GetFriendPresence) { fp_blank(c, 0x34); }
OS(GetFriendRelationship) { fp_blank(c, 1); }            // 0: none
OS(GetFriendScreenName) { fp_blank(c, 22); if (rd32(FP_USERS) && arg(c, 4)) fill(c, arg(c, 4), 0, arg(c, 2)); }    // arg 0 is the result by now, the others are untouched
OS(GetMyScreenName) { if (fp_ready(c)) { write_name(c, arg(c, 0)); ret(c, 0); } }
OS(fp_ok) { if (fp_ready(c)) ret(c, 0); }
OS(UpdateGameMode) { if (fp_ready(c)) ret(c, FP_NO_ID); }                                    // tells friends what one plays
OS(ResultToErrorCode) { ret(c, player_code(rd32(arg(c, 0)), LIB_FP, 101)); }
OS(SetNotificationHandler) {                             // no friends, no news: it is never called
  if (!fp_ready(c)) return;
  wr32(FP_HANDLER, arg(c, 1)); wr32(FP_HANDLER + 4, arg(c, 2)); wr32(FP_HANDLER + 8, arg(c, 0));
  ret(c, 0);
}

// ---- nn_ndm: the console's downloads in the background. There are none to pause ----
OS(NdmInitialize) { wr32(NDM_USERS, rd32(NDM_USERS) + 1); ret(c, 0); }
OS(NdmFinalize) { const uint32_t n = rd32(NDM_USERS); if (n) wr32(NDM_USERS, n - 1); ret(c, n ? 0 : failure(STATUS, LIB_NDM, 0)); }
OS(SuspendDaemons) { wr32(PAUSED, rd32(PAUSED) | (arg(c, 0) & 7)); ret(c, 0); }
OS(ResumeDaemons) { wr32(PAUSED, rd32(PAUSED) & ~arg(c, 0)); ret(c, 0); }

// ---- nn_nfp: an amiibo reader that never sees a figure ----
constexpr uint32_t NFP_WRONG_STATE = failure(STATUS, LIB_NFP, 200), NFP_NO_POINTER = failure(USAGE, LIB_NFP, 111);
enum : uint32_t { NFP_OFF = 0, NFP_IDLE = 1, NFP_LOOKING = 2 };
OS(NfpInitialize) { wr32(NFP_STATE, NFP_IDLE); ret(c, 0); }
OS(NfpFinalize) { wr32(NFP_STATE, NFP_OFF); ret(c, 0); }
OS(GetNfpState) { ret(c, rd32(NFP_STATE)); }
static void look_for(Context& c, uint32_t state) { if (rd32(NFP_STATE) == NFP_OFF) { ret(c, NFP_WRONG_STATE); return; } wr32(NFP_STATE, state); ret(c, 0); }
OS(StartDetection) { look_for(c, NFP_LOOKING); }
OS(StopDetection) { look_for(c, NFP_IDLE); }
OS(needs_figure) { ret(c, NFP_WRONG_STATE); }
static void nfp_clear(Context& c, uint32_t size) { if (!arg(c, 0)) { ret(c, NFP_NO_POINTER); return; } fill(c, arg(c, 0), 0, size); ret(c, 0); }
OS(InitializeCreateInfo) { nfp_clear(c, 0x3C); }
OS(InitializeRegisterInfoSet) { nfp_clear(c, 0xA4); }

// ---- nn_temp: numbers for temporary folders. The folders themselves do not exist yet: files opened in one are not found ----
enum : int { FS_TOO_MANY = -3, FS_NOT_FOUND = -6 };
static uint32_t temp_dir(uint64_t id) { for (uint32_t i = 0; id && i < MAX_TEMP; ++i) if (rd64(TEMP_DIRS + i * 8) == id) return TEMP_DIRS + i * 8; return 0; }
OS(TEMPCreateAndInitTempDir) {                           // {most bytes, disk or USB, number (out)}. Guess: how many may be open
  for (uint32_t i = 0; i < MAX_TEMP; ++i) if (const uint32_t at = TEMP_DIRS + i * 8; !rd64(at)) {
    const uint32_t n = rd32(TEMP_MADE) + 1;
    wr32(TEMP_MADE, n); wr64(at, 0x534D344C00000000ull | n); wr64(arg(c, 2), rd64(at));
    ret(c, 0);
    return;
  }
  ret(c, (uint32_t)FS_TOO_MANY);
}
OS(TEMPShutdownTempDir) { const uint32_t at = temp_dir(arg64(c, 0)); if (at) wr64(at, 0); ret(c, at ? 0 : (uint32_t)FS_NOT_FOUND); }
OS(TEMPShutdown) { fill(c, TEMP_DIRS, 0, MAX_TEMP * 8); }
OS(TEMPChangeOthersMode) { ret(c, (uint32_t)FS_NOT_FOUND); }                                 // of a file in one, and there are no files

// ---- nn_uds: local wireless. Not there ----
constexpr uint32_t NO_WIRELESS = failure(STATUS, LIB_COMMON, 0);                             // Guess: nobody has published this library's codes
OS(no_wireless) { ret(c, NO_WIRELESS); }
OS(UdsStart) { ret(c, UDS_SPACE); }                      // runs before main; Cemu returns 32 bytes too
OS(CreateLocalCommunicationId) { ret(c, arg(c, 0) << 8 | (arg(c, 1) & 1)); }                 // Guess: as on the 3DS. Only used to make a network, which fails
OS(CreateEndpoint) { if (arg(c, 0)) wr32(arg(c, 0), 0); ret(c, NO_WIRELESS); }
OS(GetConnectionStatus) { if (arg(c, 0)) fill(c, arg(c, 0), 0, 0x30); ret(c, NO_WIRELESS); }
OS(ReceiveFrom) { if (arg(c, 2)) wr32(arg(c, 2), 0); if (arg(c, 3)) wr16(c, arg(c, 3), 0); ret(c, NO_WIRELESS); }

// ---- nsysnet: sockets ----
constexpr uint32_t THREAD_ERRNO = 0x300;                 // in the console's thread object, as in threads.cpp
enum SocketError : uint32_t { BAD_FAMILY = 21, NOT_A_SOCKET = 24, NO_ROUTE = 30, NOT_STARTED = 43 };
static void set_error(uint32_t e) { wr32(sched::self().handle + THREAD_ERRNO, e); }
static void socket_failure(Context& c, uint32_t e) { set_error(rd32(SOCKETS_READY) ? e : (uint32_t)NOT_STARTED); ret(c, ~0u); }
OS(socket_lib_init) { wr32(SOCKETS_READY, 1); ret(c, 0); }
OS(socket_lib_finish) { wr32(SOCKETS_READY, 0); ret(c, 0); }
OS(socketlasterr) { ret(c, rd32(sched::self().handle + THREAD_ERRNO)); }
OS(mw_socket) { socket_failure(c, NO_ROUTE); }           // a console offline may give one that leads nowhere. This tells the game sooner
OS(no_socket) { socket_failure(c, NOT_A_SOCKET); }       // so whatever number the game passes is not one
OS(select) {                                             // {most, read, write, errors, time}
  if (!rd32(SOCKETS_READY)) { socket_failure(c, NOT_STARTED); return; }
  uint32_t asked = 0; const uint32_t time = arg(c, 4);
  for (int i = 1; i < 4; ++i) if (arg(c, i)) { asked |= rd32(arg(c, i)); wr32(arg(c, i), 0); }
  if (asked) { socket_failure(c, NOT_A_SOCKET); return; }
  if (time) if (const uint64_t ticks = rd32(time) * sched::TICKS_PER_SECOND + rd32(time + 4) * sched::TICKS_PER_SECOND / 1000000) sched::sleep(ticks);    // some games sleep like this
  set_error(0); ret(c, 0);
}
OS(gethostbyname) { ret(c, 0); }                         // no name server, not even for numbers written as names
OS(getaddrinfo) { if (arg(c, 3)) wr32(arg(c, 3), 0); ret(c, 8); }                            // 8: no such name
OS(same) { (void)c; }                                    // the console already keeps numbers in the network's order
OS(same16) { ret(c, arg(c, 0) & 0xFFFF); }
OS(inet_ntoa) {                                          // the address travels as a pointer, like every struct
  uint32_t to = ADDRESS_TEXT;
  for (uint32_t i = 0; i < 4; ++i) {
    const uint32_t v = r8(c, arg(c, 0) + i);
    if (i) wr8(c, to++, '.');
    if (v >= 100) wr8(c, to++, '0' + v / 100);
    if (v >= 10) wr8(c, to++, '0' + v / 10 % 10);
    wr8(c, to++, '0' + v % 10);
  }
  wr8(c, to, 0); ret(c, ADDRESS_TEXT);
}
OS(inet_pton) {                                          // 1 read, 0 not an address, -1 not a kind we know
  uint32_t at = arg(c, 1), address = 0;
  if (arg(c, 0) != 2) { set_error(BAD_FAMILY); ret(c, ~0u); return; }
  for (int part = 0; part < 4; ++part) {
    uint32_t v = 0, digits = 0;
    for (; r8(c, at) >= '0' && r8(c, at) <= '9' && digits < 4; ++digits) v = v * 10 + r8(c, at++) - '0';
    if (!digits || digits > 3 || v > 255 || r8(c, at) != (part < 3 ? '.' : 0)) { ret(c, 0); return; }
    ++at; address = address << 8 | v;
  }
  wr32(arg(c, 2), address); ret(c, 1);
}
// Safe connections: certificates can be chosen, but there is nothing to use them on
enum : uint32_t { NSSL_NO_CONTEXT = (uint32_t)-0x280001, NSSL_TOO_MANY = (uint32_t)-0x28002D };
static bool nssl(uint32_t n) { return n < 32 && rd32(NSSL_OPEN) >> n & 1; }
OS(NSSLFinish) { wr32(NSSL_OPEN, 0); ret(c, 0); }
OS(NSSLCreateContext) {
  const uint32_t open = rd32(NSSL_OPEN); uint32_t n = 0;
  while (n < 32 && open >> n & 1) ++n;
  if (n == 32) { ret(c, NSSL_TOO_MANY); return; }        // Guess: the console's limit
  wr32(NSSL_OPEN, open | 1u << n); wr32(NSSL_GROUPS + n * 4, 0); ret(c, n);
}
OS(NSSLDestroyContext) { const uint32_t n = arg(c, 0); if (!nssl(n)) { ret(c, NSSL_NO_CONTEXT); return; } wr32(NSSL_OPEN, rd32(NSSL_OPEN) & ~(1u << n)); ret(c, 0); }
OS(NSSLAddServerPKIGroups) {                             // {context, groups, how many are good (out), how many are not (out)}
  const uint32_t n = arg(c, 0);
  if (!nssl(n)) { ret(c, NSSL_NO_CONTEXT); return; }
  const uint32_t groups = rd32(NSSL_GROUPS + n * 4) | (arg(c, 1) & 3);
  wr32(NSSL_GROUPS + n * 4, groups);
  if (arg(c, 2)) wr32(arg(c, 2), (groups & 1 ? 6 : 0) + (groups & 2 ? 33 : 0));              // Nintendo's certificates, then everybody's
  if (arg(c, 3)) wr32(arg(c, 3), 0);
  ret(c, 0);
}

// ---- nlibcurl: downloads. Everything works until it has to connect ----
enum : uint32_t { CURL_NOT_STARTED = 2, CURL_BAD_ADDRESS = 3, CURL_CANNOT_CONNECT = 7, CURL_BAD_ARGUMENT = 43 };
constexpr uint32_t CURL_MARK = 0x4375726C, CURL_HANDLE = 64, OPTION_ADDRESS = 10002;         // a handle: {mark, has an address}. The game never looks inside
static uint32_t curl_alloc(Context& c, uint32_t size) { const uint32_t f = rd32(CURL_MALLOC); return f ? call_guest(c, f, size) : heap_alloc(c, rd32(BASE_HEAPS + 4), size, 0x40); }
static void curl_free(Context& c, uint32_t block) { if (!block) return; const uint32_t f = rd32(CURL_FREE); if (f) call_guest(c, f, block); else heap_free(c, rd32(BASE_HEAPS + 4), block); }
static uint32_t curl_copy(Context& c, uint32_t from) {
  if (const uint32_t f = rd32(CURL_STRDUP)) return call_guest(c, f, from);
  uint32_t n = 0;
  while (r8(c, from + n)) ++n;
  const uint32_t to = curl_alloc(c, n + 1);
  if (to) copy(c, to, from, n + 1);
  return to;
}
static bool curl_handle(uint32_t h) { return h && rd32(h) == CURL_MARK; }
OS(curl_global_init_mem) {                               // {flags, malloc, free, realloc, strdup, calloc}
  for (int i = 1; i < 6; ++i) if (!arg(c, i)) { ret(c, CURL_NOT_STARTED); return; }
  if (!rd32(CURL_USERS)) { wr32(CURL_USERS, 1); wr32(CURL_MALLOC, arg(c, 1)); wr32(CURL_FREE, arg(c, 2)); wr32(CURL_STRDUP, arg(c, 4)); wr32(CURL_CALLOC, arg(c, 5)); }
  ret(c, 0);
}
OS(curl_global_cleanup) { const uint32_t n = rd32(CURL_USERS); if (n) wr32(CURL_USERS, n - 1); if (n == 1) fill(c, CURL_MALLOC, 0, 16); }
OS(mw_curl_easy_init) {
  if (!rd32(CURL_USERS)) wr32(CURL_USERS, 1);            // starts with the default heap if the game did not start it
  const uint32_t f = rd32(CURL_CALLOC), h = f ? call_guest(c, f, 1, CURL_HANDLE) : curl_alloc(c, CURL_HANDLE);
  if (h) { fill(c, h, 0, CURL_HANDLE); wr32(h, CURL_MARK); }
  ret(c, h);
}
OS(curl_easy_cleanup) { const uint32_t h = arg(c, 0); if (!curl_handle(h)) return; wr32(h, 0); curl_free(c, h); }
OS(curl_easy_setopt) {                                   // {handle, option, value}: only one of them changes what happens here
  if (!curl_handle(arg(c, 0))) { ret(c, CURL_BAD_ARGUMENT); return; }
  if (arg(c, 1) == OPTION_ADDRESS) wr32(arg(c, 0) + 4, arg(c, 2) != 0);
  ret(c, 0);
}
OS(curl_easy_perform) { const uint32_t h = arg(c, 0); ret(c, !curl_handle(h) ? CURL_BAD_ARGUMENT : rd32(h + 4) ? CURL_CANNOT_CONNECT : CURL_BAD_ADDRESS); }
OS(curl_easy_pause) { ret(c, curl_handle(arg(c, 0)) ? 0 : (uint32_t)CURL_BAD_ARGUMENT); }
OS(curl_formfree) { if (arg(c, 0)) stop(c, "curl_formfree: a form that we never made"); }
OS(curl_slist_append) {                                  // {text, next} in a row. 0 when there is no memory, and the old list stays good
  const uint32_t list = arg(c, 0), text = curl_copy(c, arg(c, 1));
  if (!text) { ret(c, 0); return; }
  const uint32_t item = curl_alloc(c, 8);
  if (!item) { curl_free(c, text); ret(c, 0); return; }
  wr32(item, text); wr32(item + 4, 0);
  uint32_t last = list;
  while (last && rd32(last + 4)) last = rd32(last + 4);
  if (last) wr32(last + 4, item);
  ret(c, list ? list : item);
}
OS(curl_slist_free_all) { for (uint32_t i = arg(c, 0); i;) { const uint32_t next = rd32(i + 4); curl_free(c, rd32(i)); curl_free(c, i); i = next; } }

void init_network(Context& c) {
  fill(c, NET, 0, 0x6000);
  if (!make_thread(c, NET_THREAD, native(answer_loop), 0, 0, NET_STACK, NET_STACK_SIZE, -1, 2)) stop(c, "no room for the network's thread");
  sched::resume(NET_THREAD);
}

#define E(n) {#n, n}
static const Entry act[] = {{"AcquireNexServiceToken__Q2_2nn3actFP26ACTNexAuthenticationResultUi", AcquireNexServiceToken}, {"Cancel__Q2_2nn3actFv", nothing_ok}, {"Finalize__Q2_2nn3actFv", ActFinalize},
  {"GetAccountId__Q2_2nn3actFPc", GetAccountId}, {"GetErrorCode__Q2_2nn3actFRCQ2_2nn6Result", ActGetErrorCode}, {"GetMiiEx__Q2_2nn3actFP12FFLStoreDataUc", GetMiiEx}, {"GetMiiName__Q2_2nn3actFPw", GetMiiName},
  {"GetMii__Q2_2nn3actFP12FFLStoreData", GetMii}, {"GetNumOfAccounts__Q2_2nn3actFv", GetNumOfAccounts}, {"GetParentalControlSlotNoEx__Q2_2nn3actFPUcUc", GetParentalControlSlotNoEx},
  {"GetPrincipalId__Q2_2nn3actFv", no}, {"GetSimpleAddressId__Q2_2nn3actFv", GetSimpleAddressId}, {"GetSlotNoEx__Q2_2nn3actFRC7ACTUuid", GetSlotNoEx}, {"GetSlotNo__Q2_2nn3actFv", GetSlotNo},
  {"GetTransferableIdEx__Q2_2nn3actFPULUiUc", GetTransferableIdEx}, {"GetUtcOffset__Q2_2nn3actFv", GetUtcOffset}, {"GetUuidEx__Q2_2nn3actFP7ACTUuidUc", GetUuidEx}, {"GetUuid__Q2_2nn3actFP7ACTUuid", GetUuid},
  {"HasNfsAccount__Q2_2nn3actFv", no}, {"Initialize__Q2_2nn3actFv", ActInitialize}, {"IsNetworkAccount__Q2_2nn3actFv", no}, {"IsSlotOccupied__Q2_2nn3actFUc", IsSlotOccupied}};
static const Entry ac[] = {{"Close__Q2_2nn2acFv", nothing_ok}, {"ConnectAsync__Q2_2nn2acFv", nothing_ok}, {"Finalize__Q2_2nn2acFv", nothing}, {"GetAssignedAddress__Q2_2nn2acFPUl", no_address},
  {"GetAssignedSubnet__Q2_2nn2acFPUl", no_address}, {"GetConnectStatus__Q2_2nn2acFPQ3_2nn2ac6Status", GetConnectStatus}, {"GetLastErrorCode__Q2_2nn2acFPUi", GetLastErrorCode},
  {"Initialize__Q2_2nn2acFv", nothing_ok}, {"IsApplicationConnected__Q2_2nn2acFPb", IsApplicationConnected}};
static const Entry acp[] = {{"ACPMiiWrap", acp_unsupported}, {"ACPMiiUnwrap", acp_unsupported}};
static const Entry aoc[] = {E(AOC_CalculateWorkBufferSize), {"AOC_CloseTitle", nothing_ok}, E(AOC_DebugRealDeviceAccess), E(AOC_GetPurchaseInfo), {"AOC_Initialize", nothing_ok}, E(AOC_ListTitle), E(AOC_OpenTitle)};
static const Entry fp[] = {{"AddBlackListAsync__Q2_2nn2fpFUiPFQ2_2nn6ResultPv_vPv", AddBlackListAsync}, {"AddFriendRequestAsync__Q2_2nn2fpFUiUcPCwT2T3PFQ2_2nn6ResultPv_vPv", AddFriendRequestAsync},
  {"AddRecentPlayRecord__Q2_2nn2fpFPCQ3_2nn2fp16RecentPlayRecordUi", fp_ok}, {"Finalize__Q2_2nn2fpFv", FpFinalize}, {"GetBlackList__Q2_2nn2fpFPUiT1UiT3", fp_list}, {"GetFriendList__Q2_2nn2fpFPUiT1UiT3", fp_list},
  {"GetFriendMii__Q2_2nn2fpFP12FFLStoreDataPCUiUi", GetFriendMii}, {"GetFriendPresence__Q2_2nn2fpFPQ3_2nn2fp14FriendPresencePCUiUi", GetFriendPresence},
  {"GetFriendRelationship__Q2_2nn2fpFPUcPCUiUi", GetFriendRelationship}, {"GetFriendScreenName__Q2_2nn2fpFPA11_wPCUiUibPUc", GetFriendScreenName}, {"GetMyPrincipalId__Q2_2nn2fpFv", no},
  {"GetMyScreenName__Q2_2nn2fpFPw", GetMyScreenName}, {"HasLoggedIn__Q2_2nn2fpFv", no}, {"Initialize__Q2_2nn2fpFv", FpInitialize}, {"IsInitialized__Q2_2nn2fpFv", FpIsInitialized},
  {"LoginAsync__Q2_2nn2fpFPFQ2_2nn6ResultPv_vPv", fp_async0}, {"Logout__Q2_2nn2fpFv", fp_ok}, {"RegisterAccountAsync__Q2_2nn2fpFPFQ2_2nn6ResultPv_vPv", fp_async0},
  {"ResultToErrorCode__Q2_2nn2fpFQ2_2nn6Result", ResultToErrorCode}, {"SetNotificationHandler__Q2_2nn2fpFUiPFQ3_2nn2fp16NotificationTypeUiPv_vPv", SetNotificationHandler},
  {"UpdateGameMode__Q2_2nn2fpFPCQ3_2nn2fp8GameModePCwUi", UpdateGameMode}};
static const Entry ndm[] = {{"EnableHomeButtonMenuAndBgProcess__Q2_2nn3ndmFi", nothing_ok}, {"Finalize__Q2_2nn3ndmFv", NdmFinalize}, {"Initialize__Q2_2nn3ndmFv", NdmInitialize},
  {"ResumeDaemons__Q2_2nn3ndmFUi", ResumeDaemons}, {"SuspendDaemons__Q2_2nn3ndmFUi", SuspendDaemons}};
static const Entry nfp[] = {{"CreateApplicationArea__Q2_2nn3nfpFRCQ3_2nn3nfp25ApplicationAreaCreateInfo", needs_figure}, {"DeleteApplicationArea__Q2_2nn3nfpFv", needs_figure}, {"Finalize__Q2_2nn3nfpFv", NfpFinalize},
  {"Flush__Q2_2nn3nfpFv", needs_figure}, {"Format__Q2_2nn3nfpFPCUci", needs_figure}, {"GetNfpCommonInfo__Q2_2nn3nfpFPQ3_2nn3nfp10CommonInfo", needs_figure},
  {"GetNfpReadOnlyInfo__Q2_2nn3nfpFPQ3_2nn3nfp12ReadOnlyInfo", needs_figure}, {"GetNfpRegisterInfo__Q2_2nn3nfpFPQ3_2nn3nfp12RegisterInfo", needs_figure}, {"GetNfpState__Q2_2nn3nfpFv", GetNfpState},
  {"GetTagInfo__Q2_2nn3nfpFPQ3_2nn3nfp7TagInfo", needs_figure}, {"InitializeCreateInfo__Q2_2nn3nfpFPQ3_2nn3nfp25ApplicationAreaCreateInfo", InitializeCreateInfo},
  {"InitializeRegisterInfoSet__Q2_2nn3nfpFPQ3_2nn3nfp15RegisterInfoSet", InitializeRegisterInfoSet}, {"Initialize__Q2_2nn3nfpFv", NfpInitialize}, {"Mount__Q2_2nn3nfpFv", needs_figure},
  {"OpenApplicationArea__Q2_2nn3nfpFUi", needs_figure}, {"ReadApplicationArea__Q2_2nn3nfpFPvUi", needs_figure}, {"Restore__Q2_2nn3nfpFv", needs_figure},
  {"SetNfpRegisterInfo__Q2_2nn3nfpFRCQ3_2nn3nfp15RegisterInfoSet", needs_figure}, {"StartDetection__Q2_2nn3nfpFv", StartDetection}, {"StopDetection__Q2_2nn3nfpFv", StopDetection},
  {"Unmount__Q2_2nn3nfpFv", needs_figure}, {"WriteApplicationArea__Q2_2nn3nfpFPCvUiRCQ3_2nn3nfp5TagId", needs_figure}};
static const Entry temp[] = {E(TEMPChangeOthersMode), E(TEMPCreateAndInitTempDir), {"TEMPInit", nothing_ok}, E(TEMPShutdown), E(TEMPShutdownTempDir)};
static const Entry uds[] = {{"AllowToConnect__Q3_2nn3uds4CafeFv", no_wireless}, {"Attach__Q3_2nn3uds4CafeFPQ4_2nn3uds4Cafe18EndpointDescriptorUsUcUi", no_wireless},
  {"CreateEndpoint__Q3_2nn3uds4CafeFPQ4_2nn3uds4Cafe18EndpointDescriptor", CreateEndpoint}, {"CreateLocalCommunicationId__Q3_2nn3uds4CafeFUib", CreateLocalCommunicationId},
  {"CreateNetwork__Q3_2nn3uds4CafeFUcT1UiPCcT3T1PCvT3", no_wireless}, {"DestroyEndpoint__Q3_2nn3uds4CafeFPQ4_2nn3uds4Cafe18EndpointDescriptor", no_wireless},
  {"DestroyNetwork__Q3_2nn3uds4CafeFv", no_wireless}, {"DisallowToConnect__Q3_2nn3uds4CafeFb", no_wireless}, {"Finalize__Q3_2nn3uds4CafeFv", nothing},
  {"GetConnectionStatus__Q3_2nn3uds4CafeFPQ4_2nn3uds4Cafe16ConnectionStatus", GetConnectionStatus}, {"GetNodeInformation__Q3_2nn3uds4CafeFPQ4_2nn3uds4Cafe15NodeInformationUs", no_wireless},
  {"Initialize__Q3_2nn3uds4CafeFPvUi", no_wireless}, {"PollStateChange__Q3_2nn3uds4CafeFUc", no_wireless},
  {"ReceiveFrom__Q3_2nn3uds4CafeFRCQ4_2nn3uds4Cafe18EndpointDescriptorPvPUiPUsUiUc", ReceiveFrom}, {"SendTo__Q3_2nn3uds4CafeFRCQ4_2nn3uds4Cafe18EndpointDescriptorPCvUiUsUcT5", no_wireless},
  {"__sti___11_uds_Api_cpp_f5d9abb2", UdsStart}};
static const Entry sockets[] = {E(NSSLAddServerPKIGroups), E(NSSLCreateContext), E(NSSLDestroyContext), E(NSSLFinish), {"NSSLInit", nothing_ok}, {"bind", no_socket}, {"freeaddrinfo", nothing}, E(getaddrinfo), E(gethostbyname),
  {"getsockname", no_socket}, {"htonl", same}, {"htons", same16}, E(inet_ntoa), E(inet_pton), E(mw_socket), {"ntohl", same}, {"ntohs", same16}, {"recv", no_socket}, {"recvfrom", no_socket}, E(select), {"send", no_socket},
  {"sendto", no_socket}, {"sendto_multi", no_socket}, {"set_resolver_allocator", nothing_ok}, {"setsockopt", no_socket}, {"shutdown", no_socket}, E(socket_lib_finish), E(socket_lib_init), {"socketclose", no_socket}, E(socketlasterr)};
static const Entry curl[] = {E(curl_easy_cleanup), E(curl_easy_pause), E(curl_easy_perform), E(curl_easy_setopt), E(curl_formfree), E(curl_global_cleanup), E(curl_global_init_mem), E(curl_slist_append), E(curl_slist_free_all),
  E(mw_curl_easy_init)};
const Module act_module = {"nn_act", act, sizeof act / sizeof *act};
const Module ac_module = {"nn_ac", ac, sizeof ac / sizeof *ac};
const Module acp_module = {"nn_acp", acp, sizeof acp / sizeof *acp};
const Module aoc_module = {"nn_aoc", aoc, sizeof aoc / sizeof *aoc};
const Module fp_module = {"nn_fp", fp, sizeof fp / sizeof *fp};
const Module ndm_module = {"nn_ndm", ndm, sizeof ndm / sizeof *ndm};
const Module nfp_module = {"nn_nfp", nfp, sizeof nfp / sizeof *nfp};
const Module temp_module = {"nn_temp", temp, sizeof temp / sizeof *temp};
const Module uds_module = {"nn_uds", uds, sizeof uds / sizeof *uds};
const Module sockets_module = {"nsysnet", sockets, sizeof sockets / sizeof *sockets};
const Module curl_module = {"nlibcurl", curl, sizeof curl / sizeof *curl};
}  // namespace os
