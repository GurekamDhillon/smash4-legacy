/* Miiverse and background downloads with no network: objects, errors, tasks, then a loop that uses them while the test
   goes back in time. SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long long u64; typedef long long s64; typedef void *P;
#define TICKS 62156250LL
extern void OSReport(const char *f, ...);
#define API(r, n, ...) extern r n(__VA_ARGS__)
API(void, OSSleepTicks, s64); API(void *, memset, void *, int, u32); API(void *, memcpy, void *, const void *, u32); API(void, exit, int);
extern void *(*MEMAllocFromDefaultHeapEx)(u32, int); extern void (*MEMFreeToDefaultHeap)(void *);
#define OBJ(name) __ct__Q3_2nn3olv##name##Fv
#define OF(f, name, args) f##__Q3_2nn3olv##name##args
#define B(f, name, args) f##__Q3_2nn4boss##name##args
API(P, __ct__Q3_2nn3olv12MainAppParamFv, P); API(P, __ct__Q3_2nn3olv15InitializeParamFv, P); API(P, __ct__Q3_2nn3olv16UploadedPostDataFv, P); API(P, __ct__Q3_2nn3olv19DownloadedTopicDataFv, P); API(P, __ct__Q3_2nn3olv19StartPortalAppParamFv, P);
API(P, __ct__Q3_2nn3olv19UploadPostDataParamFv, P); API(P, __ct__Q3_2nn3olv19UploadedCommentDataFv, P); API(P, __ct__Q3_2nn3olv21UploadedCommunityDataFv, P); API(P, __ct__Q3_2nn3olv24UploadCommunityDataParamFv, P);
API(P, __ct__Q3_2nn3olv25DownloadPostDataListParamFv, P); API(P, __ct__Q3_2nn3olv25UploadedDirectMessageDataFv, P); API(P, __ct__Q3_2nn3olv28DownloadCommentDataListParamFv, P); API(P, __ct__Q3_2nn3olv28UploadDirectMessageDataParamFv, P);
API(P, __ct__Q3_2nn3olv28UploadEmpathyToPostDataParamFv, P); API(P, __ct__Q3_2nn3olv28UploadPostDataByPostAppParamFv, P); API(P, __ct__Q3_2nn3olv30DownloadCommunityDataListParamFv, P); API(P, __ct__Q3_2nn3olv34DownloadDirectMessageDataListParamFv, P);
API(P, __ct__Q3_2nn3olv34UploadFavoriteToCommunityDataParamFv, P); API(P, __ct__Q3_2nn3olv37UploadDirectMessageDataByPostAppParamFv, P);
API(void, __dt__Q3_2nn3olv15UploadParamBaseFv, P, u32); API(void, __dt__Q3_2nn3olv16UploadedDataBaseFv, P, u32); API(void, __dt__Q3_2nn3olv28UploadPostDataByPostAppParamFv, P, u32);
API(u32, Initialize__Q2_2nn3olvFPCQ3_2nn3olv15InitializeParam, P); API(u32, Initialize__Q2_2nn3olvFPQ3_2nn3olv12MainAppParamPCQ3_2nn3olv15InitializeParam, P, P); API(u32, Finalize__Q2_2nn3olvFv, void); API(u32, Cancel__Q2_2nn3olvFv, void);
API(u32, SwitchToOnlineMode__Q2_2nn3olvFv, void); API(u32, GetErrorCode__Q2_2nn3olvFRCQ2_2nn6Result, const u32 *);
API(u32, DownloadCommunityDataList__Q2_2nn3olvFPQ3_2nn3olv23DownloadedCommunityDataPUiUiPCQ3_2nn3olv30DownloadCommunityDataListParam, P, u32 *, u32, P);
API(u32, DownloadPostDataList__Q2_2nn3olvFPQ3_2nn3olv19DownloadedTopicDataPQ3_2nn3olv18DownloadedPostDataPUiUiPCQ3_2nn3olv25DownloadPostDataListParam, P, P, u32 *, u32, P);
API(u32, StartPortalApp__Q2_2nn3olvFPCQ3_2nn3olv19StartPortalAppParam, P); API(u32, UploadPostDataByPostApp__Q2_2nn3olvFPCQ3_2nn3olv28UploadPostDataByPostAppParam, P); API(u32, GetResultByPostApp__Q2_2nn3olvFv, void);
API(u32, SetFlags__Q3_2nn3olv15InitializeParamFUi, P, u32); API(u32, SetWork__Q3_2nn3olv15InitializeParamFPUcUi, P, P, u32); API(u32, SetSysArgs__Q3_2nn3olv15InitializeParamFPCvUi, P, P, u32);
API(u32, TestFlags__Q3_2nn3olv12MainAppParamCFUi, P, u32); API(char *, GetPostId__Q3_2nn3olv12MainAppParamCFv, P); API(u32, GetAppData__Q3_2nn3olv12MainAppParamCFPUcPUiUi, P, P, u32 *, u32);
API(u32, SetPostId__Q3_2nn3olv19StartPortalAppParamFPCc, P, const char *); API(u32, SetCommunityId__Q3_2nn3olv19StartPortalAppParamFUi, P, u32); API(u32, SetPostId__Q3_2nn3olv28UploadEmpathyToPostDataParamFPCc, P, const char *);
API(u32, TestFlags__Q3_2nn3olv18DownloadedDataBaseCFUi, P, u32); API(u32, GetUserPid__Q3_2nn3olv18DownloadedDataBaseCFv, P); API(s64, GetPostDate__Q3_2nn3olv18DownloadedDataBaseCFv, P); API(int, GetFeeling__Q3_2nn3olv18DownloadedDataBaseCFv, P);
API(u32, GetLanguageId__Q3_2nn3olv18DownloadedDataBaseCFv, P); API(u32, GetCountryId__Q3_2nn3olv18DownloadedDataBaseCFv, P); API(u32, GetMiiData__Q3_2nn3olv18DownloadedDataBaseCFP12FFLStoreData, P, P);
API(u32, GetBodyText__Q3_2nn3olv18DownloadedDataBaseCFPwUi, P, u16 *, u32); API(u32, GetBodyMemo__Q3_2nn3olv18DownloadedDataBaseCFPUcPUiUi, P, P, u32 *, u32); API(u32, GetAppData__Q3_2nn3olv18DownloadedDataBaseCFPUcPUiUi, P, P, u32 *, u32);
API(char *, GetPostId__Q3_2nn3olv18DownloadedPostDataCFv, P); API(u32, GetCommunityId__Q3_2nn3olv18DownloadedPostDataCFv, P); API(u32, GetEmpathyCount__Q3_2nn3olv18DownloadedPostDataCFv, P); API(u32, GetCommentCount__Q3_2nn3olv18DownloadedPostDataCFv, P);
API(u32, TestFlags__Q3_2nn3olv23DownloadedCommunityDataCFUi, P, u32); API(u32, GetCommunityId__Q3_2nn3olv23DownloadedCommunityDataCFv, P); API(u32, GetOwnerPid__Q3_2nn3olv23DownloadedCommunityDataCFv, P);
API(u32, GetTitleText__Q3_2nn3olv23DownloadedCommunityDataCFPwUi, P, u16 *, u32); API(u32, GetDescriptionText__Q3_2nn3olv23DownloadedCommunityDataCFPwUi, P, u16 *, u32); API(u32, GetAppData__Q3_2nn3olv23DownloadedCommunityDataCFPUcPUiUi, P, P, u32 *, u32);
API(u32, SetLanguageId__Q3_2nn3olv25DownloadPostDataListParamFUc, P, u8); API(u32, SetPostDataMaxNum__Q3_2nn3olv25DownloadPostDataListParamFUi, P, u32); API(u32, SetPostDate__Q3_2nn3olv25DownloadPostDataListParamFL, P, s64);
API(u32, SetBodyTextMaxLength__Q3_2nn3olv25DownloadPostDataListParamFUi, P, u32); API(u32, SetCommunityId__Q3_2nn3olv25DownloadPostDataListParamFUi, P, u32); API(u32, SetCommunityDataMaxNum__Q3_2nn3olv30DownloadCommunityDataListParamFUi, P, u32);
API(char *, GetPostId__Q3_2nn3olv16UploadedPostDataCFv, P); API(char *, GetCommentId__Q3_2nn3olv19UploadedCommentDataCFv, P); API(u32, GetCommonData__Q3_2nn3olv16UploadedDataBaseFPUiPUcT1Ui, P, u32 *, P, u32 *, u32);
API(u32, SetTitleText__Q3_2nn3olv24UploadCommunityDataParamFPCw, P, const u16 *); API(u32, SetCommunityId__Q3_2nn3olv24UploadCommunityDataParamFUi, P, u32); API(u32, SetCommunityId__Q3_2nn3olv34UploadFavoriteToCommunityDataParamFUi, P, u32);
API(u32, SetAppData__Q3_2nn3olv15UploadParamBaseFPCUcUi, P, P, u32); API(u32, SetBodyMemo__Q3_2nn3olv15UploadParamBaseFPCUcUi, P, P, u32); API(u32, SetBodyText__Q3_2nn3olv15UploadParamBaseFPCw, P, const u16 *);
API(u32, SetBodyTextMaxLength__Q3_2nn3olv15UploadParamBaseFUi, P, u32); API(u32, SetExternalImageData__Q3_2nn3olv15UploadParamBaseFPCUcUi, P, P, u32); API(u32, SetExternalImageData__Q3_2nn3olv15UploadParamBaseFPCUcUiT1T2, P, P, u32, P, u32);
API(u32, AddCommonData__Q3_2nn3olv15UploadParamBaseFUiPCUcT1, P, u32, P, u32); API(u32, SetWork__Q3_2nn3olv28UploadPostDataByPostAppParamFPUcUi, P, P, u32);

API(u32, Initialize__Q2_2nn4bossFv, void); API(void, Finalize__Q2_2nn4bossFv, void); API(u32, GetTaskIdList__Q2_2nn4bossFPQ3_2nn4boss6TaskIDUiPUiN22, P, u32, u32 *, u32, u32);
API(P, __ct__Q3_2nn4boss15NbdlTaskSettingFv, P); API(P, __ct__Q3_2nn4boss17PlayReportSettingFv, P); API(P, __ct__Q3_2nn4boss24DataStoreDownloadSettingFv, P); API(P, __ct__Q3_2nn4boss4TaskFv, P); API(P, __ct__Q3_2nn4boss5TitleFv, P);
API(P, __ct__Q3_2nn4boss6NsDataFv, P); API(P, __ct__Q3_2nn4boss6TaskIDFv, P); API(P, __ct__Q3_2nn4boss7StorageFv, P); API(P, __ct__Q3_2nn4boss8DataNameFv, P); API(P, __ct__Q4_2nn4boss9datastore13DataStoreDataFv, P); API(P, __ct__Q3_2nn4boss10TaskResultFv, P);
API(P, __ct__Q3_2nn4boss10TaskResultFQ2_2nn6Result, P, u32 *); API(P, __as__Q3_2nn4boss10TaskResultFQ3_2nn4boss10TaskResult, P, P); API(u32, IsSuccess__Q3_2nn4boss10TaskResultCFv, P); API(u32, GetValue__Q3_2nn4boss10TaskResultCFv, P);
API(void, __dt__Q3_2nn4boss15NbdlTaskSettingFv, P, u32); API(void, __dt__Q3_2nn4boss17PlayReportSettingFv, P, u32); API(void, __dt__Q3_2nn4boss24DataStoreDownloadSettingFv, P, u32); API(void, __dt__Q3_2nn4boss4TaskFv, P, u32);
API(void, __dt__Q3_2nn4boss5TitleFv, P, u32); API(void, __dt__Q3_2nn4boss6NsDataFv, P, u32); API(void, __dt__Q3_2nn4boss7StorageFv, P, u32); API(void, __dt__Q4_2nn4boss9datastore13DataStoreDataFv, P, u32);
API(u32, Initialize__Q3_2nn4boss15NbdlTaskSettingFPCcLT1, P, const char *, s64, const char *); API(void, Initialize__Q3_2nn4boss17PlayReportSettingFPvUi, P, P, u32); API(u32, Set__Q3_2nn4boss17PlayReportSettingFPCcUi, P, const char *, u32);
API(u32, Initialize__Q3_2nn4boss24DataStoreDownloadSettingFUiPCwT1ULbT5PCc, P, u32, const u16 *, u32, u64, u32, u32, const char *);
API(u32, __eq__Q3_2nn4boss6TaskIDCFPCc, P, const char *); API(u32, Initialize__Q3_2nn4boss4TaskFPCc, P, const char *); API(u32, Register__Q3_2nn4boss4TaskFRQ3_2nn4boss11TaskSetting, P, P);
API(u32, RegisterForImmediateRun__Q3_2nn4boss4TaskFRCQ3_2nn4boss11TaskSetting, P, P); API(u32, Unregister__Q3_2nn4boss4TaskFv, P); API(u32, IsRegistered__Q3_2nn4boss4TaskCFv, P); API(u32, Run__Q3_2nn4boss4TaskFb, P, u32);
API(u32, StartScheduling__Q3_2nn4boss4TaskFb, P, u32); API(u32, StopScheduling__Q3_2nn4boss4TaskFv, P); API(u32, UpdateIntervalSec__Q3_2nn4boss4TaskFUi, P, u32); API(u32, UpdateLifeTimeSec__Q3_2nn4boss4TaskFL, P, s64);
API(u32, Wait__Q3_2nn4boss4TaskFQ3_2nn4boss13TaskWaitState, P, u32); API(u32, Wait__Q3_2nn4boss4TaskFUiQ3_2nn4boss13TaskWaitState, P, u32, u32); API(u32, GetResult__Q3_2nn4boss4TaskCFPUi, P, P, u32 *);
API(u32, GetOptoutFlag__Q3_2nn4boss5TitleCFv, P); API(u32, SetOptoutFlag__Q3_2nn4boss5TitleFb, P, u32); API(u32, Initialize__Q3_2nn4boss7StorageFPCcQ3_2nn4boss11StorageKind, P, const char *, u32);
API(u32, GetDataList__Q3_2nn4boss7StorageCFPQ3_2nn4boss8DataNameUiPUiT2, P, P, u32, u32 *, u32); API(u32, Initialize__Q3_2nn4boss6NsDataFRCQ3_2nn4boss7StoragePCc, P, P, const char *);
API(u32, Seek__Q3_2nn4boss6NsDataFLQ3_2nn4boss12PositionBase, P, s64, u32); API(u32, Read__Q3_2nn4boss6NsDataFPLPvUi, P, s64 *, P, u32); API(u64, GetSize__Q3_2nn4boss6NsDataCFv, P); API(u64, GetCreatedTime__Q3_2nn4boss6NsDataCFv, P);
API(u32, GetReadFlag__Q3_2nn4boss6NsDataCFv, P); API(u32, SetReadFlag__Q3_2nn4boss6NsDataFb, P, u32); API(u32, Delete__Q3_2nn4boss6NsDataFv, P); API(u32, GetAttributes__Q4_2nn4boss9datastore13DataStoreDataCFPQ4_2nn4boss9datastore14DataAttributes, P, P);

volatile u32 pads[2], quit;
static u32 bad, checks;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 20) OSReport("BAD line %d: %s\n", __LINE__, #x); } } while (0)
#define OLV_OK 0x01100080u
#define ERR(n) (0xC1100000u | (n) << 7)
#define BOSS_OK 0x00200080u
#define INVALID 0xC0203780u
#define NO_TASK 0xA021F900u
#define NO_FILE 0xA021FB00u
#define NO_NET 0xA0223A00u
static u8 big[0x12100] __attribute__((aligned(64))), work[0x10000] __attribute__((aligned(64))), memo[0x2582C] __attribute__((aligned(64))); static u8 pool[0xD000] __attribute__((aligned(64))); static u32 allocs, frees; static P last;
#define W(p, at) (*(u32 *)((u8 *)(p) + (at)))
static void *my_alloc(u32 size, int align) { ++allocs; if (size > sizeof pool || align != 8) return 0; memset(pool, 0x77, sizeof pool); return last = pool; }
static void my_free(void *p) { ++frees; CHECK(p == last); }
static int text_is(const char *a, const char *b) { while (*a && *a == *b) ++a, ++b; return *a == *b; }
static u32 clean(u32 from) { u32 i; for (i = from; i < sizeof big; ++i) if (big[i] != 0x5A) return 0; return 1; }

static const struct { P (*make)(P); u32 size; } olv[] = {{OBJ(12MainAppParam), 8}, {OBJ(15InitializeParam), 0x18}, {OBJ(16UploadedPostData), 0xC008}, {OBJ(19DownloadedTopicData), 8}, {OBJ(19StartPortalAppParam), 0x2C}, {OBJ(19UploadPostDataParam), 0x48},
  {OBJ(19UploadedCommentData), 0xC008}, {OBJ(21UploadedCommunityData), 0x10748}, {OBJ(24UploadCommunityDataParam), 0x914}, {OBJ(25DownloadPostDataListParam), 0x1000}, {OBJ(25UploadedDirectMessageData), 0xC008}, {OBJ(28DownloadCommentDataListParam), 0x40},
  {OBJ(28UploadDirectMessageDataParam), 0x48}, {OBJ(28UploadEmpathyToPostDataParam), 0x24}, {OBJ(28UploadPostDataByPostAppParam), 0x48}, {OBJ(30DownloadCommunityDataListParam), 0x5C}, {OBJ(34DownloadDirectMessageDataListParam), 0x40},
  {OBJ(34UploadFavoriteToCommunityDataParam), 8}, {OBJ(37UploadDirectMessageDataByPostAppParam), 0x48}};
static const struct { P (*make)(P); void (*drop)(P, u32); u32 size, vtable; } boss[] = {{B(__ct, 15NbdlTaskSetting, Fv), B(__dt, 15NbdlTaskSetting, Fv), 0x1004, 0x1000}, {B(__ct, 17PlayReportSetting, Fv), B(__dt, 17PlayReportSetting, Fv), 0x1220, 0x1000},
  {B(__ct, 24DataStoreDownloadSetting, Fv), B(__dt, 24DataStoreDownloadSetting, Fv), 0x1004, 0x1000}, {B(__ct, 4Task, Fv), B(__dt, 4Task, Fv), 0x20, 0x18}, {B(__ct, 5Title, Fv), B(__dt, 5Title, Fv), 0x18, 0x10}, {B(__ct, 6NsData, Fv), B(__dt, 6NsData, Fv), 0x58, 0x50},
  {B(__ct, 7Storage, Fv), B(__dt, 7Storage, Fv), 0x28, 0x20}, {__ct__Q4_2nn4boss9datastore13DataStoreDataFv, __dt__Q4_2nn4boss9datastore13DataStoreDataFv, 0x58, 0x50}};
static void object_part(void) {
  u32 i, a; P p; typedef void (*Drop)(P, u32);
  for (i = 0; i < sizeof olv / sizeof *olv; ++i) { memset(big, 0x5A, sizeof big); CHECK(olv[i].make(big) == big); CHECK(W(big, 0) == 0 && clean(olv[i].size)); }
  for (i = 0; i < sizeof boss / sizeof *boss; ++i) { memset(big, 0x5A, sizeof big); CHECK(boss[i].make(big) == big && W(big, 0) == 0 && clean(boss[i].size)); boss[i].drop(big, 0); CHECK(clean(boss[i].size)); }
  /* no object: they make one, and the destructor gives it back only when told to */
  p = OBJ(16UploadedPostData)(0); CHECK(p != 0); __dt__Q3_2nn3olv16UploadedDataBaseFv(p, 0); __dt__Q3_2nn3olv16UploadedDataBaseFv(p, 1); CHECK(OBJ(16UploadedPostData)(0) == p); __dt__Q3_2nn3olv16UploadedDataBaseFv(p, 1); __dt__Q3_2nn3olv16UploadedDataBaseFv(0, 1);
  { void *(*was)(u32, int) = MEMAllocFromDefaultHeapEx; void (*was_free)(void *) = MEMFreeToDefaultHeap; MEMAllocFromDefaultHeapEx = my_alloc; MEMFreeToDefaultHeap = my_free;
    p = OBJ(28UploadPostDataByPostAppParam)(0); CHECK(p && allocs == 1); __dt__Q3_2nn3olv28UploadPostDataByPostAppParamFv(p, 1); CHECK(frees == 1); p = OBJ(19UploadPostDataParam)(0); __dt__Q3_2nn3olv15UploadParamBaseFv(p, 3); CHECK(allocs == 2 && frees == 2);
    CHECK(OBJ(21UploadedCommunityData)(0) == 0 && allocs == 3);                              /* no room */
    for (i = 0; i < sizeof boss / sizeof *boss; ++i) { a = frees; p = boss[i].make(0); CHECK(p && W(p, boss[i].vtable)); boss[i].drop(p, 0); CHECK(frees == a); p = boss[i].make(p); (*(Drop **)((u8 *)p + boss[i].vtable))[3](p, 1); CHECK(frees == a + 1); }
    MEMAllocFromDefaultHeapEx = was; MEMFreeToDefaultHeap = was_free; }
}
static void miiverse_part(void) {
  static u32 init[16], main_app[1024], param[1024], out[64]; static u16 wide[300], got[300]; u32 r, n = 9, i; const char *post = "AYMHAAACAAADVHkBCdEfGh";
  r = 0xA119C600; CHECK(GetErrorCode__Q2_2nn3olvFRCQ2_2nn6Result(&r) == 1155004); r = ERR(207); CHECK(GetErrorCode__Q2_2nn3olvFRCQ2_2nn6Result(&r) == 1150207); r = OLV_OK; CHECK(GetErrorCode__Q2_2nn3olvFRCQ2_2nn6Result(&r) == 1159999); r = NO_NET; CHECK(GetErrorCode__Q2_2nn3olvFRCQ2_2nn6Result(&r) == 1159999);
  OBJ(15InitializeParam)(init); OBJ(12MainAppParam)(main_app); CHECK(init[1] == 7039);
  CHECK(StartPortalApp__Q2_2nn3olvFPCQ3_2nn3olv19StartPortalAppParam(param) == ERR(205) && SwitchToOnlineMode__Q2_2nn3olvFv() == ERR(205)); CHECK(Initialize__Q2_2nn3olvFPCQ3_2nn3olv15InitializeParam(init) == ERR(204));
  CHECK(OF(SetWork, 15InitializeParam, FPUcUi)(init, 0, 0x10000) == ERR(204) && OF(SetWork, 15InitializeParam, FPUcUi)(init, work, 0xFFFF) == ERR(203) && OF(SetWork, 15InitializeParam, FPUcUi)(init, work, 0x10000) == OLV_OK && init[2] == (u32)work && init[3] == 0x10000);
  CHECK(OF(SetSysArgs, 15InitializeParam, FPCvUi)(init, 0, 4) == ERR(204) && OF(SetSysArgs, 15InitializeParam, FPCvUi)(init, work, 0) == ERR(201) && OF(SetSysArgs, 15InitializeParam, FPCvUi)(init, work, 44) == OLV_OK && init[4] == (u32)work && init[5] == 44);
  CHECK(Initialize__Q2_2nn3olvFPCQ3_2nn3olv15InitializeParam(init) >> 31); CHECK(OF(SetFlags, 15InitializeParam, FUi)(init, 1) == OLV_OK);        /* cannot connect */
  CHECK(Initialize__Q2_2nn3olvFPQ3_2nn3olv12MainAppParamPCQ3_2nn3olv15InitializeParam(main_app, init) == OLV_OK && Initialize__Q2_2nn3olvFPCQ3_2nn3olv15InitializeParam(init) == ERR(206));
  CHECK(!OF(TestFlags, 12MainAppParam, CFUi)(main_app, ~0u) && !*OF(GetPostId, 12MainAppParam, CFv)(main_app) && OF(GetAppData, 12MainAppParam, CFPUcPUiUi)(main_app, work, &n, 10) == ERR(208) && n == 0);
  CHECK(SwitchToOnlineMode__Q2_2nn3olvFv() >> 31 && Cancel__Q2_2nn3olvFv() == OLV_OK && GetResultByPostApp__Q2_2nn3olvFv() == (0xA1100000 | 301 << 7) && UploadPostDataByPostApp__Q2_2nn3olvFPCQ3_2nn3olv28UploadPostDataByPostAppParam(param) == ERR(207));
  OBJ(25DownloadPostDataListParam)(param); OF(SetCommunityId, 25DownloadPostDataListParam, FUi)(param, 77); n = 9; memset(big, 0x5A, sizeof big);
  CHECK(DownloadPostDataList__Q2_2nn3olvFPQ3_2nn3olv19DownloadedTopicDataPQ3_2nn3olv18DownloadedPostDataPUiUiPCQ3_2nn3olv25DownloadPostDataListParam(big, big + 0x1000, &n, 1, param) == ERR(207) && n == 0 && W(big, 4) == 77 && W(big, 0xFFC) == 0 && clean(0x1000));
  n = 9; CHECK(DownloadCommunityDataList__Q2_2nn3olvFPQ3_2nn3olv23DownloadedCommunityDataPUiUiPCQ3_2nn3olv30DownloadCommunityDataListParam(big, &n, 1, param) == ERR(207) && n == 0);
  CHECK(OF(SetLanguageId, 25DownloadPostDataListParam, FUc)(param, 5) == OLV_OK && param[14] == 0x05010000 && OF(SetPostDataMaxNum, 25DownloadPostDataListParam, FUi)(param, 0) == ERR(201) && OF(SetPostDataMaxNum, 25DownloadPostDataListParam, FUi)(param, 30) == OLV_OK && param[15] == 30);
  CHECK(OF(SetPostDate, 25DownloadPostDataListParam, FL)(param, 0x123456789ALL) == OLV_OK && W(param, 0x8B0) == 0x12 && W(param, 0x8B4) == 0x3456789A); CHECK(OF(SetBodyTextMaxLength, 25DownloadPostDataListParam, FUi)(param, 256) == ERR(201) && OF(SetBodyTextMaxLength, 25DownloadPostDataListParam, FUi)(param, 255) == OLV_OK && W(param, 0x8C0) == 255);
  OBJ(30DownloadCommunityDataListParam)(param); CHECK(param[3] == 0xFFFFFFFE && param[22] == 0xFFFFFFFE && OF(SetCommunityDataMaxNum, 30DownloadCommunityDataListParam, FUi)(param, 0) == ERR(201)); param[3] = 4; param[9] = 5;
  CHECK(OF(SetCommunityDataMaxNum, 30DownloadCommunityDataListParam, FUi)(param, 1) == ERR(201) && OF(SetCommunityDataMaxNum, 30DownloadCommunityDataListParam, FUi)(param, 2) == OLV_OK && param[2] == 2);
  OBJ(19StartPortalAppParam)(param); CHECK(OF(SetPostId, 19StartPortalAppParam, FPCc)(param, post) == OLV_OK && text_is((char *)param + 12, post) && OF(SetPostId, 19StartPortalAppParam, FPCc)(param, "AYMHAAACAAADVHkBCdEfGhI") == ERR(201) && OF(SetCommunityId, 19StartPortalAppParam, FUi)(param, ~0u) == ERR(201));
  OBJ(28UploadEmpathyToPostDataParam)(param); CHECK(OF(SetPostId, 28UploadEmpathyToPostDataParam, FPCc)(param, post) == OLV_OK && text_is((char *)param + 4, post));
  /* objects as a download would leave them */
  for (i = 0; i < 300; ++i) wide[i] = 'a' + i % 26; memset(big, 0, sizeof big); W(big, 0) = 0x51; W(big, 4) = 1234; W(big, 0x28) = 1; W(big, 0x2C) = 2; big[0x30] = 3; big[0x39] = 7; big[0x3A] = 49; memcpy(big + 0x3C, wide, 40); W(big, 0x23C) = 20; W(big, 0xA374) = 0xABCD; W(big, 0xA774) = 12; W(big, 0xAA80) = 99; W(big, 0xAADC) = 98; W(big, 0xC008) = 5; W(big, 0xC00C) = 6; W(big, 0xC010) = 8; big[8] = 'q';
  CHECK(OF(TestFlags, 18DownloadedDataBase, CFUi)(big, 0x10) == 1 && !OF(TestFlags, 18DownloadedDataBase, CFUi)(big, 2) && OF(GetUserPid, 18DownloadedDataBase, CFv)(big) == 1234 && OF(GetPostDate, 18DownloadedDataBase, CFv)(big) == 0x100000002LL && OF(GetFeeling, 18DownloadedDataBase, CFv)(big) == 3);
  big[0x30] = 6; CHECK(OF(GetFeeling, 18DownloadedDataBase, CFv)(big) == 0 && OF(GetLanguageId, 18DownloadedDataBase, CFv)(big) == 7 && OF(GetCountryId, 18DownloadedDataBase, CFv)(big) == 49 && *OF(GetPostId, 18DownloadedPostData, CFv)(big) == 'q');
  CHECK(OF(GetCommunityId, 18DownloadedPostData, CFv)(big) == 5 && OF(GetEmpathyCount, 18DownloadedPostData, CFv)(big) == 6 && OF(GetCommentCount, 18DownloadedPostData, CFv)(big) == 8);
  memset(got, 0x5A, sizeof got); CHECK(OF(GetBodyText, 18DownloadedDataBase, CFPwUi)(big, got, 30) == OLV_OK && got[19] == wide[19] && !got[20] && !got[29] && got[30] == 0x5A5A); CHECK(OF(GetBodyText, 18DownloadedDataBase, CFPwUi)(big, got, 5) == OLV_OK && got[4] == wide[4]);
  CHECK(OF(GetBodyText, 18DownloadedDataBase, CFPwUi)(big, 0, 5) == ERR(204) && OF(GetBodyText, 18DownloadedDataBase, CFPwUi)(big, got, 0) == ERR(203)); CHECK(OF(GetMiiData, 18DownloadedDataBase, CFP12FFLStoreData)(big, out) == OLV_OK && out[0] == 99 && out[23] == 98 && out[24] == 0);
  CHECK(OF(GetAppData, 18DownloadedDataBase, CFPUcPUiUi)(big, out, &n, 100) == OLV_OK && n == 12 && out[0] == 0xABCD && OF(GetAppData, 18DownloadedDataBase, CFPUcPUiUi)(big, out, &n, 8) == OLV_OK && n == 8); CHECK(OF(GetBodyMemo, 18DownloadedDataBase, CFPUcPUiUi)(big, memo, &n, 0x2582B) == ERR(203) && OF(GetBodyMemo, 18DownloadedDataBase, CFPUcPUiUi)(big, memo, &n, 0x2582C) == ERR(208));
  W(big, 0) = 0; CHECK(OF(GetBodyText, 18DownloadedDataBase, CFPwUi)(big, got, 5) == ERR(208) && OF(GetAppData, 18DownloadedDataBase, CFPUcPUiUi)(big, out, &n, 8) == ERR(208) && OF(GetMiiData, 18DownloadedDataBase, CFP12FFLStoreData)(big, out) == ERR(208));
  memset(big, 0, sizeof big); W(big, 0) = 7; W(big, 4) = 11; W(big, 8) = 12; memcpy(big + 0xC, wide, 256); W(big, 0x10C) = 10; memcpy(big + 0x110, wide, 80); W(big, 0x714) = 6; W(big, 0x314) = 0x1234;
  CHECK(OF(TestFlags, 23DownloadedCommunityData, CFUi)(big, 4) == 1 && OF(GetCommunityId, 23DownloadedCommunityData, CFv)(big) == 11 && OF(GetOwnerPid, 23DownloadedCommunityData, CFv)(big) == 12); CHECK(OF(GetTitleText, 23DownloadedCommunityData, CFPwUi)(big, got, 64) == OLV_OK && got[9] == wide[9] && !got[10]);
  CHECK(OF(GetDescriptionText, 23DownloadedCommunityData, CFPwUi)(big, got, 300) == OLV_OK && got[39] == wide[39] && !got[40] && !got[299]); CHECK(OF(GetAppData, 23DownloadedCommunityData, CFPUcPUiUi)(big, out, &n, 0) == ERR(203) && OF(GetAppData, 23DownloadedCommunityData, CFPUcPUiUi)(big, out, &n, 64) == OLV_OK && n == 6);
  OBJ(19UploadedCommentData)(big); CHECK(OF(GetCommentId, 19UploadedCommentData, CFv)(big) == (char *)big + 4 && OF(GetPostId, 16UploadedPostData, CFv)(big) == (char *)big + 4 && !big[4] && OF(GetCommonData, 16UploadedDataBase, FPUiPUcT1Ui)(big, &r, work, &n, 8) == ERR(208));
  W(big, 0xA634) = 3; W(big, 0xA638) = 5; W(big, 0xA63C) = 0x61626364; CHECK(OF(GetCommonData, 16UploadedDataBase, FPUiPUcT1Ui)(big, &r, work, &n, 8) == OLV_OK && r == 3 && n == 5 && W(work, 0) == 0x61626364);
  OBJ(24UploadCommunityDataParam)(param); wide[127] = 0; CHECK(OF(SetTitleText, 24UploadCommunityDataParam, FPCw)(param, wide) == OLV_OK && ((u16 *)param)[10 + 126] == wide[126] && !((u16 *)param)[10 + 127]); wide[127] = 'x'; CHECK(OF(SetTitleText, 24UploadCommunityDataParam, FPCw)(param, wide) == ERR(203) && param[5] && OF(SetTitleText, 24UploadCommunityDataParam, FPCw)(param, 0) == OLV_OK && !param[5]);
  CHECK(OF(SetCommunityId, 24UploadCommunityDataParam, FUi)(param, 8) == OLV_OK && param[4] == 8 && OF(SetCommunityId, 24UploadCommunityDataParam, FUi)(param, ~0u) == ERR(201)); OBJ(34UploadFavoriteToCommunityDataParam)(param); CHECK(OF(SetCommunityId, 34UploadFavoriteToCommunityDataParam, FUi)(param, 9) == OLV_OK && param[1] == 9);
  OBJ(19UploadPostDataParam)(param); CHECK(OF(SetAppData, 15UploadParamBase, FPCUcUi)(param, work, 0x401) == ERR(203) && OF(SetAppData, 15UploadParamBase, FPCUcUi)(param, work, 0) == ERR(203) && OF(SetAppData, 15UploadParamBase, FPCUcUi)(param, work, 0x400) == OLV_OK && OF(SetAppData, 15UploadParamBase, FPCUcUi)(param, 0, 0) == OLV_OK);
  wide[255] = 0; CHECK(OF(SetBodyText, 15UploadParamBase, FPCw)(param, wide) == OLV_OK); wide[255] = 'x'; CHECK(OF(SetBodyText, 15UploadParamBase, FPCw)(param, wide) == ERR(203) && OF(SetBodyTextMaxLength, 15UploadParamBase, FUi)(param, 256) == ERR(201) && OF(SetBodyTextMaxLength, 15UploadParamBase, FUi)(param, 100) == OLV_OK);
  memo[2] = 2; memo[12] = 0x40; memo[13] = 1; memo[14] = 120; memo[16] = 32; memo[17] = 8; CHECK(OF(SetBodyMemo, 15UploadParamBase, FPCUcUi)(param, memo, 0x25811) == ERR(203) && OF(SetBodyMemo, 15UploadParamBase, FPCUcUi)(param, memo, 0x2582D) == ERR(203) && OF(SetBodyMemo, 15UploadParamBase, FPCUcUi)(param, memo, 0x2582C) == OLV_OK);
  memo[14] = 121; CHECK(OF(SetBodyMemo, 15UploadParamBase, FPCUcUi)(param, memo, 0x2582C) == ERR(202)); CHECK(OF(SetExternalImageData, 15UploadParamBase, FPCUcUi)(param, work, 0) == ERR(203) && OF(SetExternalImageData, 15UploadParamBase, FPCUcUi)(param, work, 9) == OLV_OK && OF(SetExternalImageData, 15UploadParamBase, FPCUcUiT1T2)(param, work, 9, work, 0) == ERR(203) && OF(SetExternalImageData, 15UploadParamBase, FPCUcUiT1T2)(param, work, 9, work, 8) == OLV_OK);
  CHECK(OF(AddCommonData, 15UploadParamBase, FUiPCUcT1)(param, 1, 0, 4) == ERR(204) && OF(AddCommonData, 15UploadParamBase, FUiPCUcT1)(param, 1, work, 0x1001) == ERR(203) && OF(AddCommonData, 15UploadParamBase, FUiPCUcT1)(param, 1, work, 0x1000) == OLV_OK); CHECK(OF(SetWork, 28UploadPostDataByPostAppParam, FPUcUi)(param, 0, 9) == ERR(204) && OF(SetWork, 28UploadPostDataByPostAppParam, FPUcUi)(param, work, 0x10000) == OLV_OK);
  CHECK(Finalize__Q2_2nn3olvFv() == OLV_OK && Cancel__Q2_2nn3olvFv() == ERR(205) && Initialize__Q2_2nn3olvFPCQ3_2nn3olv15InitializeParam(init) == OLV_OK);
}
static u32 setting[0x1220 / 4], task[8], other[8];
static void task_part(void) {
  u32 n = 9, i, id[2], list[16], result, two; static char names[70][8];
  CHECK(Initialize__Q2_2nn4bossFv() == 0 && Initialize__Q2_2nn4bossFv() == 0); Finalize__Q2_2nn4bossFv();
  B(__ct, 6TaskID, Fv)(id); CHECK(*(u8 *)id == 0 && B(__eq, 6TaskID, CFPCc)(id, "") && !B(__eq, 6TaskID, CFPCc)(id, "a"));
  B(__ct, 15NbdlTaskSetting, Fv)(setting); CHECK(((u8 *)setting)[0x2A] == 125 && W(setting, 0x30) == 28800 && W(setting, 0x3C) == 0x76A700 && W(setting, 0x18C) == 120);
  CHECK(B(Initialize, 15NbdlTaskSetting, FPCcLT1)(setting, 0, 0, 0) == INVALID && B(Initialize, 15NbdlTaskSetting, FPCcLT1)(setting, "code", 0, "12345678") == INVALID && B(Initialize, 15NbdlTaskSetting, FPCcLT1)(setting, "code", 0x300000004LL, "1234567") == BOSS_OK);
  CHECK(text_is((char *)setting + 0x7C0, "code") && text_is((char *)setting + 0x7E0, "1234567") && W(setting, 0x7F0) == 3 && W(setting, 0x7F4) == 4 && W(setting, 0x28) >> 16 == 2);
  B(__ct, 4Task, Fv)(task); B(__ct, 4Task, Fv)(other); CHECK(B(Initialize, 4Task, FPCc)(task, 0) == INVALID && B(Initialize, 4Task, FPCc)(task, "12345678") == INVALID && B(Initialize, 4Task, FPCc)(task, "news") == BOSS_OK && B(__eq, 6TaskID, CFPCc)(task + 2, "news") && !B(__eq, 6TaskID, CFPCc)(task + 2, "newsX"));
  B(Initialize, 4Task, FPCc)(other, "news2"); CHECK(!B(IsRegistered, 4Task, CFv)(task) && B(Run, 4Task, Fb)(task, 0) == NO_TASK && B(StopScheduling, 4Task, Fv)(task) == NO_TASK && B(Unregister, 4Task, Fv)(task) == NO_TASK && !B(Wait, 4Task, FQ3_2nn4boss13TaskWaitState)(task, 1) && B(GetResult, 4Task, CFPUi)(task, &n, 0) == NO_TASK && n == 0);
  CHECK(B(Register, 4Task, FRQ3_2nn4boss11TaskSetting)(task, setting) == BOSS_OK && B(IsRegistered, 4Task, CFv)(task) == 1 && !B(IsRegistered, 4Task, CFv)(other) && B(GetResult, 4Task, CFPUi)(task, &n, 0) == 0xA0220300 && !B(Wait, 4Task, FUiQ3_2nn4boss13TaskWaitState)(task, 5, 1));
  CHECK(B(Run, 4Task, Fb)(task, 1) == NO_NET && !B(Wait, 4Task, FUiQ3_2nn4boss13TaskWaitState)(task, 5, 1) && B(Run, 4Task, Fb)(task, 0) == BOSS_OK && B(Wait, 4Task, FUiQ3_2nn4boss13TaskWaitState)(task, 0, 1) == 1 && B(GetResult, 4Task, CFPUi)(task, &n, 0) == NO_NET && n == 1);
  CHECK(B(StartScheduling, 4Task, Fb)(task, 0) == BOSS_OK && B(GetResult, 4Task, CFPUi)(&result, task, &n) == (u32)&result && result == NO_NET && n == 2); CHECK(B(UpdateIntervalSec, 4Task, FUi)(task, 60) == BOSS_OK && B(UpdateLifeTimeSec, 4Task, FL)(other, 60) == NO_TASK);
  CHECK(B(RegisterForImmediateRun, 4Task, FRCQ3_2nn4boss11TaskSetting)(other, setting) == BOSS_OK && B(Wait, 4Task, FQ3_2nn4boss13TaskWaitState)(other, 1) == 1);
#define IDS GetTaskIdList__Q2_2nn4bossFPQ3_2nn4boss6TaskIDUiPUiN22
  CHECK(IDS(list, 8, &n, 0, 0) == BOSS_OK && n == 2 && text_is((char *)list, "news") && text_is((char *)(list + 2), "news2")); CHECK(IDS(list, 8, &n, 0x80000001, 1) == BOSS_OK && n == 1 && text_is((char *)list, "news2")); IDS(list, 1, &n, 0, 0); CHECK(n == 1); IDS(list, 8, &n, 0x80000002, 0); CHECK(n == 0);
  CHECK(B(Unregister, 4Task, Fv)(task) == BOSS_OK && !B(IsRegistered, 4Task, CFv)(task) && B(IsRegistered, 4Task, CFv)(other)); CHECK(B(Register, 4Task, FRQ3_2nn4boss11TaskSetting)(task, setting) == BOSS_OK && B(GetResult, 4Task, CFPUi)(task, &n, 0) == 0xA0220300 && n == 0);
  for (i = 0; i < 70; ++i) { names[i][0] = 't'; names[i][1] = '0' + i / 10; names[i][2] = '0' + i % 10; B(Initialize, 4Task, FPCc)(task, names[i]); two = B(Register, 4Task, FRQ3_2nn4boss11TaskSetting)(task, setting); CHECK(two == (i < 62 ? BOSS_OK : 0xA0220D00)); }
  for (i = 0; i < 62; ++i) { B(Initialize, 4Task, FPCc)(task, names[i]); CHECK(B(Unregister, 4Task, Fv)(task) == BOSS_OK); }
  B(__ct, 10TaskResult, Fv)(&two); CHECK(two == 0 && B(__ct, 10TaskResult, FQ2_2nn6Result)(&two, &result) == &two && B(GetValue, 10TaskResult, CFv)(&two) == NO_NET && !B(IsSuccess, 10TaskResult, CFv)(&two)); n = BOSS_OK; CHECK(B(__as, 10TaskResult, FQ3_2nn4boss10TaskResult)(&two, &n) == &two && B(IsSuccess, 10TaskResult, CFv)(&two) == 1);
  B(__ct, 17PlayReportSetting, Fv)(setting); CHECK(!B(Set, 17PlayReportSetting, FPCcUi)(setting, "k", 1)); work[0] = 1; B(Initialize, 17PlayReportSetting, FPvUi)(setting, work, 0x19001); CHECK(work[0] && !W(setting, 0x1210)); B(Initialize, 17PlayReportSetting, FPvUi)(setting, work, 0x400);
  CHECK(!work[0] && W(setting, 0x1210) == (u32)work && W(setting, 0x1214) == 0x400 && W(setting, 0x28) == 0x00067D03 && ((u8 *)setting)[0x2C] == 10 && W(setting, 0x188) == 102 << 24 && ((u8 *)setting)[0x41] == 1 && W(setting, 0x7C0) == 2 && B(Set, 17PlayReportSetting, FPCcUi)(setting, "k", 1) == 1);
  B(__ct, 24DataStoreDownloadSetting, Fv)(setting); CHECK(B(Initialize, 24DataStoreDownloadSetting, FUiPCwT1ULbT5PCc)(setting, 1, 0, 2, 3, 0, 1, "dir") == BOSS_OK && W(setting, 0x28) >> 16 == 8);
}
static void storage_part(void) {
  u32 st[10], title[6], name[8], n = 9; u8 file[0x58] __attribute__((aligned(8))); s64 size = 5;
  B(__ct, 5Title, Fv)(title); CHECK(!B(GetOptoutFlag, 5Title, CFv)(title) && B(SetOptoutFlag, 5Title, Fb)(title, 1) == BOSS_OK && B(GetOptoutFlag, 5Title, CFv)(title) == 1);
  B(__ct, 8DataName, Fv)(name); CHECK(!name[0] && !name[7]); B(__ct, 7Storage, Fv)(st); B(__ct, 6NsData, Fv)(file); CHECK(B(Initialize, 7Storage, FPCcQ3_2nn4boss11StorageKind)(st, 0, 0) == INVALID && B(Initialize, 7Storage, FPCcQ3_2nn4boss11StorageKind)(st, "folder789", 0) == BOSS_OK && text_is((char *)st + 0xB, "folder7") && st[8]);
  CHECK(B(GetDataList, 7Storage, CFPQ3_2nn4boss8DataNameUiPUiT2)(st, name, 1, &n, 0) == BOSS_OK && n == 0); CHECK(B(Initialize, 6NsData, FRCQ3_2nn4boss7StoragePCc)(file, st, 0) == INVALID && B(Initialize, 6NsData, FRCQ3_2nn4boss7StoragePCc)(file, st, "data") == BOSS_OK && text_is((char *)file, "data") && text_is((char *)file + 0x2B, "folder7"));
  st[1] = 1; CHECK(B(Initialize, 6NsData, FRCQ3_2nn4boss7StoragePCc)(file, st, 0) == BOSS_OK && text_is((char *)file, "rawcontent.dat")); B(Seek, 6NsData, FLQ3_2nn4boss12PositionBase)(file, 0x100000000LL, 0); CHECK(B(Seek, 6NsData, FLQ3_2nn4boss12PositionBase)(file, -1, 1) == BOSS_OK && W(file, 0x48) == 0 && W(file, 0x4C) == ~0u);
  CHECK(B(Seek, 6NsData, FLQ3_2nn4boss12PositionBase)(file, 3, 2) == BOSS_OK && W(file, 0x4C) == 3 && B(Seek, 6NsData, FLQ3_2nn4boss12PositionBase)(file, 3, 3) == INVALID); CHECK(B(Read, 6NsData, FPLPvUi)(file, &size, work, 10) == NO_FILE && size == 0 && B(GetSize, 6NsData, CFv)(file) == 0 && B(GetCreatedTime, 6NsData, CFv)(file) == 0);
  CHECK(!B(GetReadFlag, 6NsData, CFv)(file) && B(SetReadFlag, 6NsData, Fb)(file, 1) == NO_FILE && B(Delete, 6NsData, Fv)(file) == NO_FILE && GetAttributes__Q4_2nn4boss9datastore13DataStoreDataCFPQ4_2nn4boss9datastore14DataAttributes(file, work) == NO_FILE); B(__dt, 7Storage, Fv)(st, 0); CHECK(!st[1] && !st[8]);
}
int canvas[30000]; static u32 mixed, turns;
int entry(int argc, char **argv) {
  static u32 loop_task[8][8], title[6]; static P made[8]; u32 i, n, list[32]; char name[8] = "player0";
  object_part(); miiverse_part(); task_part(); storage_part();
  OSReport("%d checks, %d bad\n", checks, bad);
  B(__ct, 5Title, Fv)(title); B(__ct, 15NbdlTaskSetting, Fv)(setting);
  for (i = 0; i < 8; ++i) { name[6] = '0' + i; B(__ct, 4Task, Fv)(loop_task[i]); B(Initialize, 4Task, FPCc)(loop_task[i], name); }
  while (!quit) {                                  /* tasks and objects come and go when a player presses something */
    OSSleepTicks(TICKS / 60); ++turns; i = pads[0] & 7;
    if (pads[0] >> 3 & 1) B(Register, 4Task, FRQ3_2nn4boss11TaskSetting)(loop_task[i], setting); else B(Unregister, 4Task, Fv)(loop_task[i]);
    if (pads[1] & 1) B(Run, 4Task, Fb)(loop_task[pads[1] >> 1 & 7], 0); if (pads[1] >> 4 & 1) B(SetOptoutFlag, 5Title, Fb)(title, pads[1] >> 5 & 1);
    if (made[i]) { __dt__Q3_2nn3olv16UploadedDataBaseFv(made[i], 1); made[i] = 0; } else { made[i] = OBJ(16UploadedPostData)(0); if (made[i]) W(made[i], 0xA638) = pads[1]; }
    mixed = mixed * 31 + (pads[1] >> 6 & 1 ? Cancel__Q2_2nn3olvFv() : Finalize__Q2_2nn3olvFv()) + B(GetOptoutFlag, 5Title, CFv)(title) + (u32)made[i];
    for (i = 0; i < 8; ++i) { mixed = mixed * 31 + B(GetResult, 4Task, CFPUi)(loop_task[i], &n, 0) + n; if (made[i]) mixed += W(made[i], 0xA638); }
    IDS(list, 16, &n, 0, 0); mixed = mixed * 31 + n + (n ? list[1] : 0); canvas[turns % 30000] = mixed;
  }
  Finalize__Q2_2nn4bossFv(); exit(bad ? 1 : 7);
  return 0;
}
