/* The player's account, and everything that finds the console offline: friends, sockets, downloads, amiibo, local wireless.
   Then a game loop that keeps asking while the test goes back in time. SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long long u64; typedef long long s64;
#define TICKS 62156250LL
#define MS(n) (TICKS * (n) / 1000)
extern void OSReport(const char *f, ...);
#define API(r, n, ...) extern r n(__VA_ARGS__)
typedef void (*Answer)(u32 *result, void *user);
API(u32, AcquireNexServiceToken__Q2_2nn3actFP26ACTNexAuthenticationResultUi, void *, u32); API(u32, Cancel__Q2_2nn3actFv, void); API(u32, Finalize__Q2_2nn3actFv, void); API(u32, GetAccountId__Q2_2nn3actFPc, char *);
API(u32, GetErrorCode__Q2_2nn3actFRCQ2_2nn6Result, u32 *); API(u32, GetMiiEx__Q2_2nn3actFP12FFLStoreDataUc, void *, u8); API(u32, GetMiiName__Q2_2nn3actFPw, u16 *); API(u32, GetMii__Q2_2nn3actFP12FFLStoreData, void *);
API(u32, GetNumOfAccounts__Q2_2nn3actFv, void); API(u32, GetParentalControlSlotNoEx__Q2_2nn3actFPUcUc, u8 *, u8); API(u32, GetPrincipalId__Q2_2nn3actFv, void); API(u32, GetSimpleAddressId__Q2_2nn3actFv, void);
API(u32, GetSlotNoEx__Q2_2nn3actFRC7ACTUuid, void *); API(u32, GetSlotNo__Q2_2nn3actFv, void); API(u32, GetTransferableIdEx__Q2_2nn3actFPULUiUc, u64 *, u32, u8); API(s64, GetUtcOffset__Q2_2nn3actFv, void);
API(u32, GetUuidEx__Q2_2nn3actFP7ACTUuidUc, void *, u8); API(u32, GetUuid__Q2_2nn3actFP7ACTUuid, void *); API(u32, HasNfsAccount__Q2_2nn3actFv, void); API(u32, Initialize__Q2_2nn3actFv, void); API(u32, IsNetworkAccount__Q2_2nn3actFv, void); API(u32, IsSlotOccupied__Q2_2nn3actFUc, u8);
#define ACT(name, rest) name##__Q2_2nn3act##rest
API(u32, Close__Q2_2nn2acFv, void); API(u32, ConnectAsync__Q2_2nn2acFv, void); API(void, Finalize__Q2_2nn2acFv, void); API(u32, GetAssignedAddress__Q2_2nn2acFPUl, u32 *); API(u32, GetAssignedSubnet__Q2_2nn2acFPUl, u32 *);
API(u32, GetConnectStatus__Q2_2nn2acFPQ3_2nn2ac6Status, int *); API(u32, GetLastErrorCode__Q2_2nn2acFPUi, u32 *); API(u32, Initialize__Q2_2nn2acFv, void); API(u32, IsApplicationConnected__Q2_2nn2acFPb, u8 *);
#define AC(name, rest) name##__Q2_2nn2ac##rest
API(u32, AOC_CalculateWorkBufferSize, u32); API(u32, AOC_CloseTitle, void *); API(u32, AOC_GetPurchaseInfo, u32 *, u64, u16 *, u32, void *, u32); API(u32, AOC_Initialize, void); API(u32, AOC_ListTitle, u32 *, void *, u32, void *, u32); API(u32, AOC_OpenTitle, char *, void *, void *, u32);
API(u32, AddBlackListAsync__Q2_2nn2fpFUiPFQ2_2nn6ResultPv_vPv, u32, Answer, void *); API(u32, AddFriendRequestAsync__Q2_2nn2fpFUiUcPCwT2T3PFQ2_2nn6ResultPv_vPv, u32, u8, u16 *, u8, u16 *, Answer, void *);
API(u32, AddRecentPlayRecord__Q2_2nn2fpFPCQ3_2nn2fp16RecentPlayRecordUi, void *, u32); API(u32, Finalize__Q2_2nn2fpFv, void); API(u32, GetBlackList__Q2_2nn2fpFPUiT1UiT3, u32 *, u32 *, u32, u32); API(u32, GetFriendList__Q2_2nn2fpFPUiT1UiT3, u32 *, u32 *, u32, u32);
API(u32, GetFriendMii__Q2_2nn2fpFP12FFLStoreDataPCUiUi, void *, u32 *, u32); API(u32, GetFriendPresence__Q2_2nn2fpFPQ3_2nn2fp14FriendPresencePCUiUi, void *, u32 *, u32); API(u32, GetFriendRelationship__Q2_2nn2fpFPUcPCUiUi, u8 *, u32 *, u32);
API(u32, GetFriendScreenName__Q2_2nn2fpFPA11_wPCUiUibPUc, u16 *, u32 *, u32, u8, u8 *); API(u32, GetMyPrincipalId__Q2_2nn2fpFv, void); API(u32, GetMyScreenName__Q2_2nn2fpFPw, u16 *); API(u32, HasLoggedIn__Q2_2nn2fpFv, void);
API(u32, Initialize__Q2_2nn2fpFv, void); API(u32, IsInitialized__Q2_2nn2fpFv, void); API(u32, LoginAsync__Q2_2nn2fpFPFQ2_2nn6ResultPv_vPv, Answer, void *); API(u32, Logout__Q2_2nn2fpFv, void); API(u32, RegisterAccountAsync__Q2_2nn2fpFPFQ2_2nn6ResultPv_vPv, Answer, void *);
API(u32, ResultToErrorCode__Q2_2nn2fpFQ2_2nn6Result, u32 *); API(u32, SetNotificationHandler__Q2_2nn2fpFUiPFQ3_2nn2fp16NotificationTypeUiPv_vPv, u32, void *, void *); API(u32, UpdateGameMode__Q2_2nn2fpFPCQ3_2nn2fp8GameModePCwUi, void *, u16 *, u32);
#define FP(name, rest) name##__Q2_2nn2fp##rest
#define ASYNC PFQ2_2nn6ResultPv_vPv
API(u32, EnableHomeButtonMenuAndBgProcess__Q2_2nn3ndmFi, int); API(u32, Finalize__Q2_2nn3ndmFv, void); API(u32, Initialize__Q2_2nn3ndmFv, void); API(u32, ResumeDaemons__Q2_2nn3ndmFUi, u32); API(u32, SuspendDaemons__Q2_2nn3ndmFUi, u32);
API(u32, CreateApplicationArea__Q2_2nn3nfpFRCQ3_2nn3nfp25ApplicationAreaCreateInfo, void *); API(u32, DeleteApplicationArea__Q2_2nn3nfpFv, void); API(u32, Finalize__Q2_2nn3nfpFv, void); API(u32, Flush__Q2_2nn3nfpFv, void); API(u32, Format__Q2_2nn3nfpFPCUci, void *, int);
API(u32, GetNfpCommonInfo__Q2_2nn3nfpFPQ3_2nn3nfp10CommonInfo, void *); API(u32, GetNfpReadOnlyInfo__Q2_2nn3nfpFPQ3_2nn3nfp12ReadOnlyInfo, void *); API(u32, GetNfpRegisterInfo__Q2_2nn3nfpFPQ3_2nn3nfp12RegisterInfo, void *); API(u32, GetNfpState__Q2_2nn3nfpFv, void);
API(u32, GetTagInfo__Q2_2nn3nfpFPQ3_2nn3nfp7TagInfo, void *); API(u32, InitializeCreateInfo__Q2_2nn3nfpFPQ3_2nn3nfp25ApplicationAreaCreateInfo, void *); API(u32, InitializeRegisterInfoSet__Q2_2nn3nfpFPQ3_2nn3nfp15RegisterInfoSet, void *); API(u32, Initialize__Q2_2nn3nfpFv, void);
API(u32, Mount__Q2_2nn3nfpFv, void); API(u32, OpenApplicationArea__Q2_2nn3nfpFUi, u32); API(u32, ReadApplicationArea__Q2_2nn3nfpFPvUi, void *, u32); API(u32, Restore__Q2_2nn3nfpFv, void); API(u32, SetNfpRegisterInfo__Q2_2nn3nfpFRCQ3_2nn3nfp15RegisterInfoSet, void *);
API(u32, StartDetection__Q2_2nn3nfpFv, void); API(u32, StopDetection__Q2_2nn3nfpFv, void); API(u32, Unmount__Q2_2nn3nfpFv, void); API(u32, WriteApplicationArea__Q2_2nn3nfpFPCvUiRCQ3_2nn3nfp5TagId, void *, u32, void *);
#define NFP(name, rest) name##__Q2_2nn3nfp##rest
API(int, TEMPInit, void); API(void, TEMPShutdown, void); API(int, TEMPCreateAndInitTempDir, u32, u32, u64 *); API(int, TEMPShutdownTempDir, u64); API(int, TEMPChangeOthersMode, void *, void *, u64, const char *, u32, u32);
API(u32, AllowToConnect__Q3_2nn3uds4CafeFv, void); API(u32, Attach__Q3_2nn3uds4CafeFPQ4_2nn3uds4Cafe18EndpointDescriptorUsUcUi, u32 *, u16, u8, u32); API(u32, CreateEndpoint__Q3_2nn3uds4CafeFPQ4_2nn3uds4Cafe18EndpointDescriptor, u32 *);
API(u32, CreateLocalCommunicationId__Q3_2nn3uds4CafeFUib, u32, u8); API(u32, CreateNetwork__Q3_2nn3uds4CafeFUcT1UiPCcT3T1PCvT3, u8, u8, u32, const char *, u32, u8, void *, u32); API(u32, DestroyEndpoint__Q3_2nn3uds4CafeFPQ4_2nn3uds4Cafe18EndpointDescriptor, u32 *);
API(u32, DestroyNetwork__Q3_2nn3uds4CafeFv, void); API(u32, DisallowToConnect__Q3_2nn3uds4CafeFb, u8); API(void, Finalize__Q3_2nn3uds4CafeFv, void); API(u32, GetConnectionStatus__Q3_2nn3uds4CafeFPQ4_2nn3uds4Cafe16ConnectionStatus, void *);
API(u32, GetNodeInformation__Q3_2nn3uds4CafeFPQ4_2nn3uds4Cafe15NodeInformationUs, void *, u16); API(u32, Initialize__Q3_2nn3uds4CafeFPvUi, void *, u32); API(u32, PollStateChange__Q3_2nn3uds4CafeFUc, u8);
API(u32, ReceiveFrom__Q3_2nn3uds4CafeFRCQ4_2nn3uds4Cafe18EndpointDescriptorPvPUiPUsUiUc, u32 *, void *, u32 *, u16 *, u32, u8); API(u32, SendTo__Q3_2nn3uds4CafeFRCQ4_2nn3uds4Cafe18EndpointDescriptorPCvUiUsUcT5, u32 *, void *, u32, u16, u8, u8); API(void *, __sti___11_uds_Api_cpp_f5d9abb2, void);
#define UDS(name, rest) name##__Q3_2nn3uds4Cafe##rest
API(int, NSSLInit, void); API(int, NSSLFinish, void); API(int, NSSLCreateContext, int); API(int, NSSLDestroyContext, int); API(int, NSSLAddServerPKIGroups, int, u32, int *, int *);
API(int, bind, int, void *, int); API(void, freeaddrinfo, void *); API(int, getaddrinfo, const char *, const char *, void *, void **); API(void *, gethostbyname, const char *); API(int, getsockname, int, void *, int *); API(u32, htonl, u32); API(u16, htons, u16); API(u32, ntohl, u32); API(u16, ntohs, u16);
API(const char *, inet_ntoa, u32 *); API(int, inet_pton, int, const char *, u32 *); API(int, mw_socket, int, int, int); API(int, recv, int, void *, u32, int); API(int, recvfrom, int, void *, u32, int, void *, int *); API(int, select, int, u32 *, u32 *, u32 *, u32 *); API(int, send, int, void *, u32, int);
API(int, sendto, int, void *, u32, int, void *, int); API(int, sendto_multi, int, void *, u32, int, void *, int); API(int, set_resolver_allocator, void *, void *); API(int, setsockopt, int, int, int, void *, int); API(int, shutdown, int, int); API(int, socket_lib_finish, void); API(int, socket_lib_init, void); API(int, socketclose, int); API(int, socketlasterr, void);
struct List { char *text; struct List *next; };
API(int, curl_global_init_mem, u32, void *, void *, void *, void *, void *); API(void, curl_global_cleanup, void); API(void *, mw_curl_easy_init, void); API(void, curl_easy_cleanup, void *); API(int, curl_easy_setopt, void *, int, ...); API(int, curl_easy_perform, void *); API(int, curl_easy_pause, void *, int);
API(void, curl_formfree, void *); API(struct List *, curl_slist_append, struct List *, const char *); API(void, curl_slist_free_all, struct List *);
API(s64, OSGetTime, void); API(void, OSSleepTicks, s64); API(void *, memset, void *, int, u32); API(void *, memcpy, void *, const void *, u32); API(void, exit, int);

volatile u32 pads[2], quit;
static u32 bad, checks;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 20) OSReport("BAD line %d: %s\n", __LINE__, #x); } } while (0)
static int same(const void *a, const void *b, u32 n) { const u8 *x = a, *y = b; while (n--) if (*x++ != *y++) return 0; return 1; }
static int all(const void *a, u8 v, u32 n) { const u8 *x = a; while (n--) if (*x++ != v) return 0; return 1; }
static u32 length(const char *s) { u32 n = 0; while (s[n]) ++n; return n; }
static u8 big[0x400]; static u16 player[11] = {'P', 'l', 'a', 'y', 'e', 'r'};

static void account_part(void) {
  u8 mii[100], again[100], uuid[17], other[16], slot = 9; char id[20]; u16 name[12]; u32 i, k, crc = 0, r; u64 number = 5; s64 offset;
  CHECK(ACT(Initialize, Fv)() == 0 && ACT(GetNumOfAccounts, Fv)() == 1 && ACT(GetSlotNo, Fv)() == 1 && ACT(Cancel, Fv)() == 0);
  for (i = 0, k = 0; i < 256; ++i) k += ACT(IsSlotOccupied, FUc)(i) != 0; CHECK(k == 2 && ACT(IsSlotOccupied, FUc)(1) == 1 && ACT(IsSlotOccupied, FUc)(0xFE) == 1);       /* the first, by number and as "this one" */
  memset(uuid, 0x55, 17); CHECK(ACT(GetUuid, FP7ACTUuid)(uuid) == 0 && uuid[16] == 0x55 && !all(uuid, 0x55, 16) && !all(uuid, 0, 16)); CHECK(ACT(GetUuidEx, FP7ACTUuidUc)(other, 1) == 0 && same(uuid, other, 16));
  CHECK(ACT(GetSlotNoEx, FRC7ACTUuid)(uuid) == 1); other[15] ^= 1; CHECK(ACT(GetSlotNoEx, FRC7ACTUuid)(other) == 0); CHECK(ACT(GetUuidEx, FP7ACTUuidUc)(other, 0xFF) == 0 && !same(uuid, other, 16));
  memset(other, 7, 16); r = ACT(GetUuidEx, FP7ACTUuidUc)(other, 2); CHECK(r == 0xA071F480 && all(other, 7, 16) && ACT(GetErrorCode, FRCQ2_2nn6Result)(&r) == 1021001);
  memset(mii, 0x55, 100); CHECK(ACT(GetMii, FP12FFLStoreData)(mii) == 0 && all(mii + 96, 0x55, 4)); CHECK(ACT(GetMiiEx, FP12FFLStoreDataUc)(again, 1) == 0 && same(mii, again, 96) && ACT(GetMiiEx, FP12FFLStoreDataUc)(again, 3) == 0xA071F480);
  for (i = 0; i < 96; ++i) { for (k = 0; k < 8; ++k) crc = crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1; crc = (crc ^ mii[i]) & 0xFFFF; } CHECK(crc == 0 && (mii[94] || mii[95]));      /* zero over all of it, with its own checksum */
  CHECK(mii[0] == 3 && mii[3] == 0x40 && (mii[12] & 0x80)); for (i = 0, k = 0; i < 10; ++i) k += mii[0x1A + i * 2] == (player[i] & 255) && mii[0x1B + i * 2] == 0; CHECK(k == 10);
  memset(name, 0x55, 24); CHECK(ACT(GetMiiName, FPw)(name) == 0 && same(name, player, 22) && name[11] == 0x5555);
  memset(id, 0x55, 20); CHECK(ACT(GetAccountId, FPc)(id) == 0 && id[0] == 0); CHECK(ACT(GetPrincipalId, Fv)() == 0 && !ACT(IsNetworkAccount, Fv)() && !ACT(HasNfsAccount, Fv)() && ACT(GetSimpleAddressId, Fv)() == 0x31000000);
  CHECK(ACT(GetTransferableIdEx, FPULUiUc)(&number, 0x101, 1) == 0 && (u32)(number >> 32) == 0x02000004 && (u32)number == *(u32 *)(uuid + 12) && ACT(GetTransferableIdEx, FPULUiUc)(&number, 0x101, 12) == 0xA071F480);
  offset = ACT(GetUtcOffset, Fv)(); CHECK(offset == 0); CHECK(ACT(GetParentalControlSlotNoEx, FPUcUc)(&slot, 1) == 0 && slot == 1 && ACT(GetParentalControlSlotNoEx, FPUcUc)(&slot, 0) == 0xA071F480);
  memset(big, 0x55, sizeof big); r = ACT(AcquireNexServiceToken, FP26ACTNexAuthenticationResultUi)(big, 0x10101); CHECK(r == 0xA071FE80 && all(big, 0, 0x25C) && big[0x25C] == 0x55 && ACT(GetErrorCode, FRCQ2_2nn6Result)(&r) == 1021021);
  r = 0xA0C17400; CHECK(ACT(GetErrorCode, FRCQ2_2nn6Result)(&r) == 1029999); CHECK(ACT(Finalize, Fv)() == 0);
}
static void connection_part(void) {
  int status = 5; u32 v = 7, count = 9, bought[4] = {1, 1, 1, 1}; u8 connected[2] = {9, 9}; u16 ids[3] = {1, 2, 3}; char path[8] = "path";
  CHECK(AC(Initialize, Fv)() == 0 && AC(ConnectAsync, Fv)() == 0 && AC(GetConnectStatus, FPQ3_2nn2ac6Status)(&status) == 0 && status == -1); CHECK(AC(GetLastErrorCode, FPUi)(&v) == 0 && v / 10000 == 103);
  CHECK(AC(IsApplicationConnected, FPb)(connected) == 0 && connected[0] == 0 && connected[1] == 9); CHECK((int)AC(GetAssignedAddress, FPUl)(&v) < 0 && v == 0); v = 7; CHECK((int)AC(GetAssignedSubnet, FPUl)(&v) < 0 && v == 0); CHECK(AC(Close, Fv)() == 0); AC(Finalize, Fv)();
  CHECK(AOC_Initialize() == 0 && AOC_CalculateWorkBufferSize(0) == 0x80 && AOC_CalculateWorkBufferSize(10) == 0x80 + 970 && AOC_CalculateWorkBufferSize(9999) == 0x80 + 256 * 97); CHECK(AOC_ListTitle(&count, big, 10, big, 1000) == 0 && count == 0);
  CHECK(AOC_GetPurchaseInfo(bought, 0x0005000C10144F00ull, ids, 3, big, 1000) == 0 && !bought[0] && !bought[1] && !bought[2] && bought[3] == 1); CHECK(AOC_OpenTitle(path, big, big, 1000) != 0 && !path[0] && AOC_CloseTitle(big) == 0);
}
static struct { u32 result, count, order; s64 at; } news[4]; static u32 answers, called_early, inside, chained;
static void on_answer(u32 *result, void *user) {
  u32 n = (u32 *)user - (u32 *)0; if (inside) ++called_early; news[n].result = *result; ++news[n].count; news[n].order = ++answers; news[n].at = OSGetTime();
  if (n == 0 && chained) { --chained; FP(LoginAsync, FPFQ2_2nn6ResultPv_vPv)(on_answer, 0); }     /* asking again from the answer */
}
static void friends_part(void) {
  u32 count = 5, r = 0xA0C17400, pids[2] = {1, 2}; s64 t; u16 name[24]; u8 kind[4] = {9, 9, 9, 9}, language[3] = {9, 9, 9};
  CHECK(!FP(IsInitialized, Fv)() && FP(LoginAsync, FPFQ2_2nn6ResultPv_vPv)(on_answer, 0) == 0xC0C00580 && FP(GetFriendList, FPUiT1UiT3)(big, &count, 0, 10) == 0xC0C00580 && FP(Logout, Fv)() == 0xC0C00580 && count == 5);
  CHECK(FP(Initialize, Fv)() == 0 && FP(Initialize, Fv)() == 0 && FP(IsInitialized, Fv)() == 1 && FP(Finalize, Fv)() == 0 && FP(IsInitialized, Fv)() == 1); CHECK(!FP(HasLoggedIn, Fv)() && FP(GetMyPrincipalId, Fv)() == 0);
  t = OSGetTime(); inside = 1; CHECK(FP(LoginAsync, FPFQ2_2nn6ResultPv_vPv)(on_answer, (void *)0) == 0 && FP(RegisterAccountAsync, FPFQ2_2nn6ResultPv_vPv)(on_answer, (void *)4) == 0);
  CHECK(FP(AddBlackListAsync, FUiPFQ2_2nn6ResultPv_vPv)(77, on_answer, (void *)8) == 0 && FP(AddFriendRequestAsync, FUiUcPCwT2T3PFQ2_2nn6ResultPv_vPv)(77, 1, name, 2, name, on_answer, (void *)12) == 0); inside = 0; chained = 2;
  OSSleepTicks(MS(100)); CHECK(!called_early && news[0].count == 3 && news[1].count == 1 && news[2].count == 1 && news[3].count == 1 && answers == 6); CHECK(news[1].order == 2 && news[2].order == 3 && news[3].order == 4 && news[1].at > t && news[1].at - t < MS(50));
  CHECK(news[0].result == r && news[1].result == r && news[2].result == r && news[3].result == r && FP(ResultToErrorCode, FQ2_2nn6Result)(&r) == 1010744); r = 0xA071F480; CHECK(FP(ResultToErrorCode, FQ2_2nn6Result)(&r) == 1019999); CHECK(!FP(HasLoggedIn, Fv)());
  CHECK(FP(GetFriendList, FPUiT1UiT3)(big, &count, 0, 10) == 0 && count == 0); count = 5; CHECK(FP(GetBlackList, FPUiT1UiT3)(big, &count, 0, 10) == 0 && count == 0);
  memset(big, 0x55, sizeof big); CHECK(FP(GetFriendMii, FP12FFLStoreDataPCUiUi)(big, pids, 2) == 0 && all(big, 0, 192) && big[192] == 0x55); memset(big, 0x55, sizeof big); CHECK(FP(GetFriendPresence, FPQ3_2nn2fp14FriendPresencePCUiUi)(big, pids, 2) == 0 && all(big, 0, 104) && big[104] == 0x55);
  CHECK(FP(GetFriendRelationship, FPUcPCUiUi)(kind, pids, 2) == 0 && !kind[0] && !kind[1] && kind[2] == 9); memset(name, 0x55, 48); CHECK(FP(GetFriendScreenName, FPA11_wPCUiUibPUc)(name, pids, 2, 0, language) == 0 && all(name, 0, 44) && name[22] == 0x5555 && !language[1] && language[2] == 9);
  CHECK(FP(GetFriendScreenName, FPA11_wPCUiUibPUc)(name, pids, 1, 0, 0) == 0); CHECK(FP(GetMyScreenName, FPw)(name) == 0 && same(name, player, 22)); CHECK(FP(SetNotificationHandler, FUiPFQ3_2nn2fp16NotificationTypeUiPv_vPv)(~0u, on_answer, 0) == 0);
  CHECK((int)FP(UpdateGameMode, FPCQ3_2nn2fp8GameModePCwUi)(big, name, 0) < 0 && FP(AddRecentPlayRecord, FPCQ3_2nn2fp16RecentPlayRecordUi)(big, 1) == 0 && FP(Logout, Fv)() == 0); CHECK(FP(Finalize, Fv)() == 0 && !FP(IsInitialized, Fv)() && FP(Finalize, Fv)() == 0 && answers == 6);
}
static void small_part(void) {
  u64 id[9]; u32 i, k, v = 3, got = 9; u16 from = 9; u8 info[0xB0]; void *space;
  CHECK((int)Finalize__Q2_2nn3ndmFv() < 0 && Initialize__Q2_2nn3ndmFv() == 0 && SuspendDaemons__Q2_2nn3ndmFUi(5) == 0 && ResumeDaemons__Q2_2nn3ndmFUi(5) == 0 && EnableHomeButtonMenuAndBgProcess__Q2_2nn3ndmFi(1) == 0 && Finalize__Q2_2nn3ndmFv() == 0);
  CHECK(NFP(GetNfpState, Fv)() == 0 && NFP(StartDetection, Fv)() == 0xA1B06400 && NFP(StopDetection, Fv)() == 0xA1B06400 && NFP(Initialize, Fv)() == 0 && NFP(GetNfpState, Fv)() == 1); CHECK(NFP(StartDetection, Fv)() == 0 && NFP(GetNfpState, Fv)() == 2); OSSleepTicks(MS(50)); CHECK(NFP(GetNfpState, Fv)() == 2);
  memset(info, 0x55, sizeof info);
  v = 0; v += (int)NFP(Mount, Fv)() < 0; v += (int)NFP(Unmount, Fv)() < 0; v += (int)NFP(Flush, Fv)() < 0; v += (int)NFP(Restore, Fv)() < 0; v += (int)NFP(Format, FPCUci)(info, 4) < 0; v += (int)NFP(DeleteApplicationArea, Fv)() < 0; v += (int)NFP(OpenApplicationArea, FUi)(1) < 0; v += (int)NFP(ReadApplicationArea, FPvUi)(info, 4) < 0;
  v += (int)NFP(WriteApplicationArea, FPCvUiRCQ3_2nn3nfp5TagId)(info, 4, info) < 0; v += (int)NFP(CreateApplicationArea, FRCQ3_2nn3nfp25ApplicationAreaCreateInfo)(info) < 0; v += (int)NFP(SetNfpRegisterInfo, FRCQ3_2nn3nfp15RegisterInfoSet)(info) < 0; v += (int)NFP(GetNfpRegisterInfo, FPQ3_2nn3nfp12RegisterInfo)(info) < 0;
  v += (int)NFP(GetNfpCommonInfo, FPQ3_2nn3nfp10CommonInfo)(info) < 0; v += (int)NFP(GetNfpReadOnlyInfo, FPQ3_2nn3nfp12ReadOnlyInfo)(info) < 0; v += (int)NFP(GetTagInfo, FPQ3_2nn3nfp7TagInfo)(info) < 0; CHECK(v == 15 && all(info, 0x55, sizeof info));
  CHECK(NFP(InitializeCreateInfo, FPQ3_2nn3nfp25ApplicationAreaCreateInfo)(info) == 0 && all(info, 0, 0x3C) && info[0x3C] == 0x55 && NFP(InitializeCreateInfo, FPQ3_2nn3nfp25ApplicationAreaCreateInfo)(0) == 0xC1B03780); memset(info, 0x55, sizeof info); CHECK(NFP(InitializeRegisterInfoSet, FPQ3_2nn3nfp15RegisterInfoSet)(info) == 0 && all(info, 0, 0xA4) && info[0xA4] == 0x55);
  CHECK(NFP(StopDetection, Fv)() == 0 && NFP(GetNfpState, Fv)() == 1 && NFP(Finalize, Fv)() == 0 && NFP(GetNfpState, Fv)() == 0);
  CHECK(TEMPInit() == 0); for (i = 0, k = 0; i < 8; ++i) k += TEMPCreateAndInitTempDir(1000, 0, &id[i]) == 0 && id[i]; CHECK(k == 8 && TEMPCreateAndInitTempDir(1000, 0, &id[8]) == -3); for (i = 1, k = 0; i < 8; ++i) k += id[i] != id[i - 1] && id[i] != id[0]; CHECK(k == 7);
  CHECK(TEMPChangeOthersMode(big, big, id[2], "file", 4, ~0u) == -6 && TEMPShutdownTempDir(id[2]) == 0 && TEMPShutdownTempDir(id[2]) == -6 && TEMPShutdownTempDir(0) == -6); CHECK(TEMPCreateAndInitTempDir(1000, 0, &id[8]) == 0 && id[8] != id[2]); TEMPShutdown(); CHECK(TEMPShutdownTempDir(id[3]) == -6);
  space = __sti___11_uds_Api_cpp_f5d9abb2(); CHECK(space && space == __sti___11_uds_Api_cpp_f5d9abb2()); CHECK((int)UDS(Initialize, FPvUi)(big, 0x400) < 0 && UDS(CreateLocalCommunicationId, FUib)(0x10144, 1) == 0x1014401);
  v = 0; v += (int)UDS(CreateEndpoint, FPQ4_2nn3uds4Cafe18EndpointDescriptor)(&got) < 0; v += (int)UDS(Attach, FPQ4_2nn3uds4Cafe18EndpointDescriptorUsUcUi)(&got, 1, 1, 100) < 0; v += (int)UDS(CreateNetwork, FUcT1UiPCcT3T1PCvT3)(1, 8, 1, "word", 4, 0, big, 4) < 0; v += (int)UDS(AllowToConnect, Fv)() < 0; v += (int)UDS(DisallowToConnect, Fb)(0) < 0;
  v += (int)UDS(SendTo, FRCQ4_2nn3uds4Cafe18EndpointDescriptorPCvUiUsUcT5)(&got, big, 4, 1, 1, 0) < 0; v += (int)UDS(PollStateChange, FUc)(0) < 0; v += (int)UDS(GetNodeInformation, FPQ4_2nn3uds4Cafe15NodeInformationUs)(big, 1) < 0; v += (int)UDS(DestroyNetwork, Fv)() < 0; v += (int)UDS(DestroyEndpoint, FPQ4_2nn3uds4Cafe18EndpointDescriptor)(&got) < 0; CHECK(v == 10 && got == 0);
  got = 9; CHECK((int)UDS(ReceiveFrom, FRCQ4_2nn3uds4Cafe18EndpointDescriptorPvPUiPUsUiUc)(&v, big, &got, &from, 100, 0) < 0 && got == 0 && from == 0); memset(big, 0x55, 0x40); CHECK((int)UDS(GetConnectionStatus, FPQ4_2nn3uds4Cafe16ConnectionStatus)(big) < 0 && all(big, 0, 0x30) && big[0x30] == 0x55); UDS(Finalize, Fv)();
}
static void socket_part(void) {
  static const char *wrong[] = {"", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1..2.3", "1.2.3.4 ", "a.b.c.d", "0001.2.3.4", ".1.2.3.4", "1.2.3.", "-1.2.3.4"};
  u32 v = 0, i, k, sets[3], time[2]; s64 t; int size = 16, h[33], good = 9, not = 9; void *found = big;
  CHECK(mw_socket(2, 1, 6) == -1 && socketlasterr() == 43); CHECK(socket_lib_init() == 0 && mw_socket(2, 1, 6) == -1 && socketlasterr() == 30);
  k = 0; k += bind(3, big, 16) == -1; k += getsockname(3, big, &size) == -1; k += recv(3, big, 4, 0) == -1; k += recvfrom(3, big, 4, 0, big, &size) == -1; k += send(3, big, 4, 0) == -1; k += sendto(3, big, 4, 0, big, 16) == -1; k += sendto_multi(3, big, 4, 0, big, 1) == -1; k += setsockopt(3, -1, 0x1014, big, 4) == -1; k += shutdown(3, 2) == -1; k += socketclose(3) == -1; CHECK(k == 10 && socketlasterr() == 24);
  sets[0] = 8; sets[1] = sets[2] = 0; time[0] = 0; time[1] = 0; CHECK(select(32, sets, sets + 1, sets + 2, time) == -1 && socketlasterr() == 24 && sets[0] == 0); t = OSGetTime(); CHECK(select(0, 0, 0, 0, 0) == 0 && OSGetTime() - t < MS(1) && socketlasterr() == 0);
  time[0] = 1; time[1] = 250000; CHECK(select(0, sets, 0, 0, time) == 0); t = OSGetTime() - t; CHECK(t >= MS(1250) && t < MS(1252));
  CHECK(htonl(0x12345678) == 0x12345678 && ntohl(0x12345678) == 0x12345678 && htons(0x1234) == 0x1234 && ntohs(0xFEDC) == 0xFEDC && ((u32(*)(u32))htons)(0x51234) == 0x1234);
  CHECK(inet_pton(2, "192.168.0.255", &v) == 1 && v == 0xC0A800FF && inet_pton(2, "0.10.9.100", &v) == 1 && v == 0x000A0964); for (i = 0, k = 0; i < 11; ++i) k += inet_pton(2, wrong[i], &v) == 0; CHECK(k == 11 && v == 0x000A0964 && inet_pton(23, "1.2.3.4", &v) == -1);
  v = 0xC0A80A09; CHECK(same(inet_ntoa(&v), "192.168.10.9", 13)); v = 0x0064FF01; CHECK(same(inet_ntoa(&v), "0.100.255.1", 12)); v = ~0u; CHECK(same(inet_ntoa(&v), "255.255.255.255", 16));
  CHECK(!gethostbyname("example.com") && getaddrinfo("example.com", "80", 0, &found) != 0 && !found && set_resolver_allocator(on_answer, on_answer) == 0); freeaddrinfo(0);
  CHECK(NSSLInit() == 0); for (i = 0, k = 0; i < 32; ++i) { h[i] = NSSLCreateContext(0); k += h[i] >= 0 && (!i || h[i] != h[i - 1]); } CHECK(k == 32 && NSSLCreateContext(0) < 0); CHECK(NSSLAddServerPKIGroups(h[4], 1, &good, &not) == 0 && good == 6 && not == 0 && NSSLAddServerPKIGroups(h[4], 2, &good, 0) == 0 && good == 39);
  CHECK(NSSLDestroyContext(h[4]) == 0 && NSSLDestroyContext(h[4]) == -0x280001 && NSSLAddServerPKIGroups(h[4], 1, 0, 0) == -0x280001 && NSSLDestroyContext(-1) == -0x280001); h[4] = NSSLCreateContext(0); CHECK(NSSLAddServerPKIGroups(h[4], 2, &good, 0) == 0 && good == 33); CHECK(NSSLFinish() == 0 && NSSLDestroyContext(h[5]) == -0x280001);
  CHECK(socket_lib_finish() == 0 && send(3, big, 4, 0) == -1 && socketlasterr() == 43);
}
static u8 pool[8192] __attribute__((aligned(64))); static u32 at, live, given, refuse; 
static void *take(u32 n) { void *p; if (refuse && !--refuse) return 0; if (at + n > sizeof pool) at = 0; p = pool + at; at += (n + 63) & ~63; ++live; ++given; return p; }
static void drop(void *p) { if (p) --live; } static void *again_(void *p, u32 n) { return take(n); }
static char *twin(const char *s) { u32 n = length(s) + 1; char *p = take(n); if (p) memcpy(p, s, n); return p; } static void *clean(u32 a, u32 b) { void *p = take(a * b); if (p) memset(p, 0, a * b); return p; }
static void download_part(void) {
  void *h, *two; struct List *l = 0, *m; u32 i, k; char line[8] = "head 0";
  CHECK(curl_global_init_mem(3, take, drop, again_, twin, 0) == 2 && curl_global_init_mem(3, 0, drop, again_, twin, clean) == 2);
  h = mw_curl_easy_init(); CHECK(h && !given && curl_easy_perform(h) == 3 && curl_easy_setopt(h, 10002, "http://example.com") == 0 && curl_easy_perform(h) == 7 && curl_easy_perform(h) == 7); two = mw_curl_easy_init(); CHECK(two && two != h && curl_easy_perform(two) == 3); curl_easy_cleanup(two);        /* on the default heap */
  l = curl_slist_append(0, "one"); CHECK(l && same(l->text, "one", 4) && !l->next); curl_slist_free_all(l); curl_easy_cleanup(h); curl_global_cleanup();
  CHECK(curl_global_init_mem(3, take, drop, again_, twin, clean) == 0); h = mw_curl_easy_init(); CHECK(h && live == 1); CHECK(curl_easy_setopt(h, 13, 5) == 0 && curl_easy_setopt(h, 30120, 5ull) == 0 && curl_easy_pause(h, 5) == 0 && curl_easy_perform(h) == 3);
  for (i = 0, l = 0; i < 5; ++i) { line[5] = '0' + i; m = curl_slist_append(l, line); CHECK(m && (!l || m == l)); l = m; } CHECK(live == 11); for (m = l, k = 0, i = 0; m; m = m->next, ++i) { line[5] = '0' + i; k += same(m->text, line, 7); } CHECK(k == 5 && i == 5);
  refuse = 1; CHECK(!curl_slist_append(l, "x") && live == 11); refuse = 2; CHECK(!curl_slist_append(l, "x") && live == 11); for (m = l, i = 0; m; m = m->next) ++i; CHECK(i == 5);         /* no memory: nothing lost, nothing added */
  CHECK(curl_easy_setopt(h, 10023, l) == 0); curl_slist_free_all(l); curl_slist_free_all(0); CHECK(live == 1); CHECK(curl_easy_setopt(h, 10002, "http://example.com") == 0 && curl_easy_perform(h) == 7 && curl_easy_setopt(h, 10002, (char *)0) == 0 && curl_easy_perform(h) == 3);
  curl_easy_cleanup(h); CHECK(live == 0 && curl_easy_perform(h) == 43 && curl_easy_setopt(h, 13, 5) == 43 && curl_easy_pause(h, 0) == 43 && curl_easy_perform(0) == 43); curl_easy_cleanup(h); curl_easy_cleanup(0); CHECK(live == 0); refuse = 1; CHECK(!mw_curl_easy_init()); refuse = 0; curl_formfree(0); curl_global_cleanup();
  i = given; h = mw_curl_easy_init(); CHECK(h && given == i); curl_easy_cleanup(h); curl_global_cleanup();
}
static struct List *headers; static u32 turns, mixed; int canvas[30000];
int entry(int argc, char **argv) {
  u32 i; void *h; u64 id = 0; int context = -1;
  account_part(); connection_part(); friends_part(); small_part(); socket_part(); download_part();
  OSReport("%d checks, %d bad\n", checks, bad);
  curl_global_init_mem(3, take, drop, again_, twin, clean); FP(Initialize, Fv)(); NFP(Initialize, Fv)(); h = mw_curl_easy_init();
  while (!quit) {                                  /* everything that remembers something, when a player presses something */
    OSSleepTicks(TICKS / 60); ++turns;
    if (pads[0] & 0x100) FP(LoginAsync, FPFQ2_2nn6ResultPv_vPv)(on_answer, (void *)(pads[1] & 12));
    if (pads[0] & 0x200) { if (pads[1] & 0x10000) { curl_slist_free_all(headers); headers = 0; } else if (live < 30) headers = curl_slist_append(headers, pads[1] & 1 ? "short" : "a longer line"); }
    if (pads[0] & 0x400) { if (pads[1] & 0x20000) NFP(StartDetection, Fv)(); else NFP(StopDetection, Fv)(); }
    if (pads[0] & 0x800) { if (id) { mixed += TEMPShutdownTempDir(id); id = 0; } else TEMPCreateAndInitTempDir(1, 0, &id); }
    if (pads[1] & 0x40000) { if (context >= 0) { NSSLDestroyContext(context); context = -1; } else context = NSSLCreateContext(0); }
    if (pads[1] & 0x80000) curl_easy_setopt(h, 10002, pads[1] & 2 ? "http://example.com" : 0);
    for (i = 0; i < 4; ++i) mixed = mixed * 31 + news[i].count + news[i].order + (u32)news[i].at;
    mixed = mixed * 31 + answers + NFP(GetNfpState, Fv)() + (u32)id + context + curl_easy_perform(h) + live; mixed += *inet_ntoa(&mixed); canvas[turns % 30000] = mixed;
  }
  exit(bad ? 1 : 7);
  return 0;
}
