# Offline service checks

With the Windows x64 OS test libraries built, run the following from the
project root in the same developer environment.

~~~text
python tests/rollback/windows_services.py --case compat --frames 120
~~~

The guest uses synthetic sample values, in-memory files and no user accounts.
The host verifies the checks and compares memory and thread state through
seven-frame rewinds. A passing guest covers the local contracts below.
It cannot certify an actual game boot or hardware parity.

| Import | Local behavior and remaining limits |
|---|---|
| WBCSetupCalibration | Calibration cannot start without a Balance Board. See [wut WBC](https://github.com/devkitPro/wut/blob/master/include/padscore/wbc.h). |
| WENCGetEncodeData | 16-bit signed samples become high-nibble-first Yamaha ADPCM. The 32-byte opaque state lives in guest memory. Tests cover resets, continuation, short and odd buffers, invalid mode and a known input sequence. The remote speaker remains disconnected. The encoder still needs a console bit comparison. See [wut WPAD](https://github.com/devkitPro/wut/blob/master/include/padscore/wpad.h) and [Dolphin speaker decoding](https://github.com/dolphin-emu/dolphin/blob/master/Source/Core/Core/HW/WiimoteEmu/Speaker.cpp). |
| AOC_DebugRealDeviceAccess | The [void debug switch](https://www.wiiubrew.org/wiki/Nn_aoc.rpl) has no physical device to select. It cannot grant DLC access. |
| ACPMiiWrap and ACPMiiUnwrap | Both explicitly return [ACP_RESULT_UNSUPPORTED](https://github.com/devkitPro/wut/blob/master/include/nn/acp/result.h) and leave all buffers untouched. A console ACP provider remains absent. |
| UploadParamBase.GetDataTypeNum | The offline model counts successful AddCommonData requests per object and type. Construction and destruction clear those counts. The bounded guest table supports 384 distinct object/type pairs. The exact console semantics and limits remain unverified. |
| TaskResult.ErrorCode | Returns zero for local success. The offline service has no subtask details, so failures use the [general BOSS diagnostic](https://www.wiiubrew.org/wiki/Error_Codes) 104-9999. Detailed task mappings remain open. |
| SAVERollbackQuota | The guest disk journals changed nodes by account or common folder. A flush commits that quota. Reverting restores the previous directory entries and file bytes. Open handles in that quota return the existing in-use error. Cross-quota renames are rejected. Exact console edge conditions remain unverified. |

The file journal shares the previous allocation until a write. The first
edit of a committed file can need another allocation the size of that file.
The undo records consume guest disk space and rewind with play. The host's
existing store operation still writes the current whole tree after a final
frame. It has no per-account host transaction guarantee. The compatibility
guest never invokes host storage. Retain the separate disk and reopened-save
tests when integrating these changes.
