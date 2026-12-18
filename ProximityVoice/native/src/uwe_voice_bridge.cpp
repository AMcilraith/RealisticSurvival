#include "uwe_voice_bridge.hpp"

#include "log.hpp"

#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace pv {
namespace {

// RVAs in Subnautica2-Win64-Shipping.exe (/Script/UWEVoiceChat), UE 5.7.4 CL 141370.
// Located from the subsystem tick (calls TickClients with dt in xmm1), TickClients' call to
// Update3DAttributes(InputClient, &Transform), and unchanged prologues.
constexpr uintptr_t kRvaTickClients = 0x059dfbf0;
constexpr uintptr_t kRvaWriteSamples = 0x059e0550;
constexpr uintptr_t kRvaUpdate3DAttributes = 0x059e0250;
constexpr uintptr_t kRvaOnLocalCapture = 0x059dcbb0;

// Struct offsets on UUWEVoiceChatWorldSubsystem. UE 5.7 shifted every field +0x18
// (setters write LocalMuted at 0x75, mode/activation at 0xa0/0xa1, clients at 0xa8/0xb0).
constexpr size_t kSubsysOffEnabled = 0x70;
constexpr size_t kSubsysOffLocalMuted = 0x75;
constexpr size_t kSubsysOffVoiceMode = 0xa0;       // 0 = Proximity, 1 = VoiceOnly, 2 = Disabled
constexpr size_t kSubsysOffActivationMode = 0xa1;  // 0 = AlwaysOn, 1 = PushToTalk, 2 = AlwaysOff
constexpr size_t kSubsysOffClientsData = 0xa8;
constexpr size_t kSubsysOffClientsNum = 0xb0;

// Verified struct offsets on FUWEVoiceChatClient (stride 0x120 = 288 bytes)
constexpr size_t kClientStride = 0x120;
constexpr size_t kClientOffPlayerName = 0x00;      // FString (EOS ProductUserId)
constexpr size_t kClientOffPlayerNameHash = 0x10;  // uint32_t
constexpr size_t kClientOffInternalId = 0x14;      // int32_t (APlayerState::PlayerId, >= 0x100)
constexpr size_t kClientOffPrettyName = 0x18;      // FString (Display/Steam Name)
constexpr size_t kClientOffTransform = 0x80;       // FTransform (0x60 bytes)
constexpr size_t kClientOffTranslation = 0xa0;     // FVector3d (double x, y, z)
constexpr size_t kClientOffInputClient = 0xe0;     // FUWEVoiceChatFMODInputClient*
constexpr size_t kClientOffSpeakingState = 0xf0;   // FSpeakingState* (+0x08 = float SmoothDB)
constexpr size_t kClientOffState = 0x100;          // uint8_t (3 = Active)
constexpr size_t kClientOffIsLocal = 0x10c;        // bool
constexpr size_t kClientOffCachedVolume = 0x110;   // float

struct FSampleView {
  const int16_t* data;
  int32_t num_samples;
  int32_t pad;
};

struct alignas(16) FTransformD {
  double rot[4];
  double pos[3];
  double pad0;
  double scale[3];
  double pad1;
};

using FnTickClients = void(__fastcall*)(void* subsystem, float delta_time);
using FnWriteSamples = void(__fastcall*)(void* input_client, FSampleView* sample_view,
                                         int32_t sample_rate, int32_t num_channels);
using FnUpdate3DAttributes = void(__fastcall*)(void* input_client, const FTransformD* transform);
using FnOnLocalCapture = void(__fastcall*)(void* subsystem, const void* player_name_fstr,
                                           FSampleView* audio_buffer, int32_t sample_rate,
                                           int32_t num_channels);

std::mutex g_bridge_mu;
EngineState* g_engine = nullptr;
bool g_has_subsystem = false;
// Last live UUWEVoiceChatWorldSubsystem seen by the tick hook; mute/radio changes from Lua write it
// directly. Cleared on Shutdown and when leaving the world.
void* g_last_subsystem = nullptr;
bool g_radio_unmuted = false;
std::unordered_map<void*, uint64_t> g_input_to_uid;
std::vector<NativeVoiceMember> g_members;
std::string g_local_pretty_name;
std::string g_fallback_steam_name;
uint64_t g_rx_callbacks = 0;
uint64_t g_tx_callbacks = 0;
uint64_t g_tick_count = 0;

FnTickClients g_orig_tick_clients = nullptr;
FnWriteSamples g_orig_write_samples = nullptr;
FnUpdate3DAttributes g_orig_update_3d = nullptr;
FnOnLocalCapture g_orig_local_capture = nullptr;

#ifdef _WIN32

struct InlineDetour {
  void* target = nullptr;
  void* trampoline = nullptr;
  size_t stolen_len = 0;
  uint8_t orig_bytes[24]{};
  bool active = false;

  bool Install(void* fn_target, void* fn_hook, size_t prologue_len, const uint8_t* expected_prefix,
               size_t prefix_len, void** out_orig) {
    if (!fn_target || !fn_hook || prologue_len < 14 || prologue_len > sizeof(orig_bytes)) {
      return false;
    }
    if (expected_prefix && prefix_len > 0) {
      if (std::memcmp(fn_target, expected_prefix, prefix_len) != 0) {
        return false;
      }
    }
    void* tramp = VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) {
      return false;
    }
    std::memcpy(orig_bytes, fn_target, prologue_len);
    std::memcpy(tramp, fn_target, prologue_len);

    // Append 14-byte absolute jump back to (fn_target + prologue_len)
    uint8_t* jmp_back = static_cast<uint8_t*>(tramp) + prologue_len;
    jmp_back[0] = 0xFF;
    jmp_back[1] = 0x25;
    jmp_back[2] = 0x00;
    jmp_back[3] = 0x00;
    jmp_back[4] = 0x00;
    jmp_back[5] = 0x00;
    const uintptr_t resume_addr = reinterpret_cast<uintptr_t>(fn_target) + prologue_len;
    std::memcpy(jmp_back + 6, &resume_addr, sizeof(resume_addr));
    FlushInstructionCache(GetCurrentProcess(), tramp, 64);

    DWORD old_prot = 0;
    if (!VirtualProtect(fn_target, prologue_len, PAGE_EXECUTE_READWRITE, &old_prot)) {
      VirtualFree(tramp, 0, MEM_RELEASE);
      return false;
    }

    uint8_t patch[24];
    std::memset(patch, 0x90, sizeof(patch));
    patch[0] = 0xFF;
    patch[1] = 0x25;
    patch[2] = 0x00;
    patch[3] = 0x00;
    patch[4] = 0x00;
    patch[5] = 0x00;
    const uintptr_t hook_addr = reinterpret_cast<uintptr_t>(fn_hook);
    std::memcpy(patch + 6, &hook_addr, sizeof(hook_addr));
    std::memcpy(fn_target, patch, prologue_len);

    DWORD dummy = 0;
    VirtualProtect(fn_target, prologue_len, old_prot, &dummy);
    FlushInstructionCache(GetCurrentProcess(), fn_target, prologue_len);

    target = fn_target;
    trampoline = tramp;
    stolen_len = prologue_len;
    active = true;
    *out_orig = tramp;
    return true;
  }

  void Remove() {
    if (!active || !target) {
      return;
    }
    DWORD old_prot = 0;
    if (VirtualProtect(target, stolen_len, PAGE_EXECUTE_READWRITE, &old_prot)) {
      std::memcpy(target, orig_bytes, stolen_len);
      DWORD dummy = 0;
      VirtualProtect(target, stolen_len, old_prot, &dummy);
      FlushInstructionCache(GetCurrentProcess(), target, stolen_len);
    }
    active = false;
  }
};

InlineDetour g_detour_tick;
InlineDetour g_detour_write;
InlineDetour g_detour_3d;
InlineDetour g_detour_capture;

int SafeReadUeFStringToUtf8(const void* fstr_addr, char* out_buf, int out_cap) {
  if (!fstr_addr || !out_buf || out_cap <= 1) {
    return 0;
  }
  __try {
    const auto* data_ptr = *reinterpret_cast<const wchar_t* const*>(fstr_addr);
    const int32_t len =
        *reinterpret_cast<const int32_t*>(static_cast<const uint8_t*>(fstr_addr) + 8);
    const int32_t max_len =
        *reinterpret_cast<const int32_t*>(static_cast<const uint8_t*>(fstr_addr) + 12);
    if (!data_ptr || reinterpret_cast<uintptr_t>(data_ptr) < 0x10000 || len <= 1 || len > 256 ||
        max_len < len || max_len > 4096) {
      return 0;
    }
    const int wlen = len - 1;
    const int written =
        WideCharToMultiByte(CP_UTF8, 0, data_ptr, wlen, out_buf, out_cap - 1, nullptr, nullptr);
    if (written <= 0 || written >= out_cap) {
      return 0;
    }
    out_buf[written] = '\0';
    return written;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return 0;
  }
}

std::string ReadUeFString(const void* fstr_addr) {
  char buf[512]{};
  const int n = SafeReadUeFStringToUtf8(fstr_addr, buf, static_cast<int>(sizeof(buf)));
  if (n <= 0) {
    return {};
  }
  return std::string(buf, static_cast<size_t>(n));
}

uint64_t ResolveClientUid(const uint8_t* client_ptr) {
  const int32_t internal_id =
      *reinterpret_cast<const int32_t*>(client_ptr + kClientOffInternalId);
  if (internal_id > 0) {
    return static_cast<uint64_t>(static_cast<uint32_t>(internal_id));
  }
  const uint32_t name_hash =
      *reinterpret_cast<const uint32_t*>(client_ptr + kClientOffPlayerNameHash);
  if (name_hash != 0) {
    return static_cast<uint64_t>(name_hash);
  }
  return reinterpret_cast<uintptr_t>(client_ptr);
}

// Scan executable sections if RVAs ever shift in a future game patch.
uint8_t* FindPatternInModule(HMODULE mod, const uint8_t* pattern, size_t pattern_len) {
  if (!mod || !pattern || pattern_len == 0) {
    return nullptr;
  }
  auto* base = reinterpret_cast<uint8_t*>(mod);
  auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
  if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
    return nullptr;
  }
  auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
  if (nt->Signature != IMAGE_NT_SIGNATURE) {
    return nullptr;
  }
  const size_t img_size = nt->OptionalHeader.SizeOfImage;
  uint8_t* found = nullptr;
  auto* sec = IMAGE_FIRST_SECTION(nt);
  for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
    if ((sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0) {
      continue;
    }
    const size_t start = sec->VirtualAddress;
    const size_t size = sec->Misc.VirtualSize;
    if (start + size > img_size || size < pattern_len) {
      continue;
    }
    uint8_t* begin = base + start;
    const size_t limit = size - pattern_len;
    for (size_t off = 0; off <= limit; ++off) {
      if (begin[off] == pattern[0] && std::memcmp(begin + off, pattern, pattern_len) == 0) {
        // Only trust a unique match: a generic prologue (WriteSamples) occurs 50+ times in the
        // 5.7 exe, and detouring the first one would patch an unrelated function.
        if (found) {
          return nullptr;
        }
        found = begin + off;
      }
    }
  }
  return found;
}

void ApplySubsystemMuteAndMode(uint8_t* sub, EngineState* eng) {
  if (!sub || !eng) {
    return;
  }
  __try {
    // Ensure VoiceChatMode is Proximity (0) so 3D spatialization & Update3DAttributes run.
    if (sub[kSubsysOffVoiceMode] == 1) {
      sub[kSubsysOffVoiceMode] = 0;
    }

    // Synchronize local microphone mute state with SelfMute and Radio PTT.
    const bool self_muted = eng->SelfMute();
    const bool radio_tx = eng->LocalRadio();
    if (self_muted) {
      sub[kSubsysOffLocalMuted] = 1;
      g_radio_unmuted = false;
    } else if (radio_tx) {
      // Pressing Radio PTT always unmutes local mic even in Push-To-Talk mode.
      sub[kSubsysOffLocalMuted] = 0;
      g_radio_unmuted = true;
    } else if (g_radio_unmuted) {
      g_radio_unmuted = false;
      if (sub[kSubsysOffActivationMode] == 1) {
        sub[kSubsysOffLocalMuted] = 1;
      }
    } else if (sub[kSubsysOffActivationMode] == 0) {
      // AlwaysOn mode and not self-muted -> unmuted.
      sub[kSubsysOffLocalMuted] = 0;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
}

void SyncClientsFromSubsystemImpl(void* subsystem) {
  if (!subsystem || reinterpret_cast<uintptr_t>(subsystem) < 0x10000) {
    return;
  }
  auto* sub = static_cast<uint8_t*>(subsystem);
  EngineState* eng = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_bridge_mu);
    g_has_subsystem = true;
    g_last_subsystem = subsystem;
    eng = g_engine;
  }
  if (!eng) {
    return;
  }

  ApplySubsystemMuteAndMode(sub, eng);

  auto* clients_data = *reinterpret_cast<uint8_t**>(sub + kSubsysOffClientsData);
  const int32_t clients_num = *reinterpret_cast<int32_t*>(sub + kSubsysOffClientsNum);
  if (!clients_data || reinterpret_cast<uintptr_t>(clients_data) < 0x10000 || clients_num <= 0 ||
      clients_num > 64) {
    return;
  }

  std::unordered_map<void*, uint64_t> next_input_map;
  std::vector<NativeVoiceMember> next_members;
  std::string local_name;

  for (int32_t i = 0; i < clients_num; ++i) {
    uint8_t* client = clients_data + static_cast<size_t>(i) * kClientStride;
    const bool is_local = client[kClientOffIsLocal] != 0;
    const uint8_t state = client[kClientOffState];
    const auto* trans = reinterpret_cast<const double*>(client + kClientOffTranslation);

    if (is_local) {
      local_name = ReadUeFString(client + kClientOffPrettyName);
      if (std::fabs(trans[0]) > 0.01 || std::fabs(trans[1]) > 0.01 || std::fabs(trans[2]) > 0.01) {
        eng->SetLocalNativePosIfUnset(trans[0], trans[1], trans[2]);
      }
      continue;
    }

    const uint64_t uid = ResolveClientUid(client);
    void* input_client = *reinterpret_cast<void**>(client + kClientOffInputClient);
    if (input_client && reinterpret_cast<uintptr_t>(input_client) >= 0x10000) {
      next_input_map[input_client] = uid;
    }

    if (state != 3) {
      continue;
    }

    // Keep native 60+ Hz world coordinates synced when Pawn Transform is valid.
    const bool has_pos =
        (std::fabs(trans[0]) > 0.01 || std::fabs(trans[1]) > 0.01 || std::fabs(trans[2]) > 0.01);
    eng->UpdateNativeClientPose(uid, trans[0], trans[1], trans[2], has_pos);

    NativeVoiceMember m;
    m.user_id = uid;
    m.player_id = *reinterpret_cast<int32_t*>(client + kClientOffInternalId);
    m.pretty_name = ReadUeFString(client + kClientOffPrettyName);
    m.eos_id = ReadUeFString(client + kClientOffPlayerName);
    if (m.pretty_name.empty()) {
      m.pretty_name = m.eos_id;
    }
    void* spk_state = *reinterpret_cast<void**>(client + kClientOffSpeakingState);
    if (spk_state && reinterpret_cast<uintptr_t>(spk_state) >= 0x10000) {
      const float smooth_db = *reinterpret_cast<float*>(static_cast<uint8_t*>(spk_state) + 8);
      m.is_speaking = smooth_db > -50.f;
    }
    next_members.push_back(std::move(m));
  }

  {
    std::lock_guard<std::mutex> lock(g_bridge_mu);
    g_input_to_uid = std::move(next_input_map);
    g_members = std::move(next_members);
    if (!local_name.empty()) {
      g_local_pretty_name = std::move(local_name);
    }
    ++g_tick_count;
  }
}

void SyncClientsFromSubsystem(void* subsystem) {
  __try {
    SyncClientsFromSubsystemImpl(subsystem);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
}

void PreTickSubsystem(void* subsystem) {
  if (!subsystem || reinterpret_cast<uintptr_t>(subsystem) < 0x10000) {
    return;
  }
  EngineState* eng = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_bridge_mu);
    eng = g_engine;
  }
  if (eng) {
    ApplySubsystemMuteAndMode(static_cast<uint8_t*>(subsystem), eng);
  }
}

void __fastcall Hook_TickClients(void* subsystem, float delta_time) {
  PreTickSubsystem(subsystem);
  if (g_orig_tick_clients) {
    g_orig_tick_clients(subsystem, delta_time);
  }
  SyncClientsFromSubsystem(subsystem);
}

void Update3DAttributesImpl(void* input_client, const FTransformD* transform) {
  uint64_t uid = 0;
  EngineState* eng = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_bridge_mu);
    eng = g_engine;
    const auto it = g_input_to_uid.find(input_client);
    if (it != g_input_to_uid.end()) {
      uid = it->second;
    }
  }
  if (!eng || uid == 0) {
    g_orig_update_3d(input_client, transform);
    return;
  }

  const Vec3 raw_pos{transform->pos[0], transform->pos[1], transform->pos[2]};
  Vec3 virtual_pos{};
  if (eng->ComputeVirtual3DPosition(uid, raw_pos, virtual_pos)) {
    FTransformD modified = *transform;
    modified.pos[0] = virtual_pos.x;
    modified.pos[1] = virtual_pos.y;
    modified.pos[2] = virtual_pos.z;
    g_orig_update_3d(input_client, &modified);
    return;
  }

  g_orig_update_3d(input_client, transform);
}

void __fastcall Hook_Update3DAttributes(void* input_client, const FTransformD* transform) {
  if (!g_orig_update_3d || !transform) {
    return;
  }
  __try {
    Update3DAttributesImpl(input_client, transform);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_orig_update_3d(input_client, transform);
  }
}

void WriteSamplesImpl(void* input_client, FSampleView* sample_view, int32_t sample_rate,
                      int32_t num_channels) {
  if (!sample_view || !sample_view->data || sample_view->num_samples <= 0 ||
      sample_view->num_samples > 96000 || num_channels <= 0 || num_channels > 8) {
    g_orig_write_samples(input_client, sample_view, sample_rate, num_channels);
    return;
  }

  uint64_t uid = 0;
  EngineState* eng = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_bridge_mu);
    eng = g_engine;
    const auto it = g_input_to_uid.find(input_client);
    if (it != g_input_to_uid.end()) {
      uid = it->second;
    } else {
      uid = reinterpret_cast<uintptr_t>(input_client);
    }
    ++g_rx_callbacks;
  }

  if (!eng) {
    g_orig_write_samples(input_client, sample_view, sample_rate, num_channels);
    return;
  }

  const size_t total_samples = static_cast<size_t>(sample_view->num_samples);
  const size_t ch = static_cast<size_t>(num_channels);
  const size_t frames = total_samples / ch;

  static thread_local std::vector<int16_t> s_pcm_buf;
  s_pcm_buf.assign(sample_view->data, sample_view->data + total_samples);

  eng->ProcessReceived(uid, s_pcm_buf.data(), frames, sample_rate, ch);

  FSampleView modified_view{};
  modified_view.data = s_pcm_buf.data();
  modified_view.num_samples = sample_view->num_samples;
  modified_view.pad = sample_view->pad;

  g_orig_write_samples(input_client, &modified_view, sample_rate, num_channels);
}

void __fastcall Hook_WriteSamples(void* input_client, FSampleView* sample_view, int32_t sample_rate,
                                  int32_t num_channels) {
  if (!g_orig_write_samples) {
    return;
  }
  __try {
    WriteSamplesImpl(input_client, sample_view, sample_rate, num_channels);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_orig_write_samples(input_client, sample_view, sample_rate, num_channels);
  }
}

void OnLocalCaptureImpl(FSampleView* audio_buffer, int32_t sample_rate, int32_t num_channels) {
  if (audio_buffer && audio_buffer->data && audio_buffer->num_samples > 0 &&
      audio_buffer->num_samples <= 96000 && num_channels > 0 && num_channels <= 8) {
    EngineState* eng = nullptr;
    {
      std::lock_guard<std::mutex> lock(g_bridge_mu);
      eng = g_engine;
      ++g_tx_callbacks;
    }
    if (eng) {
      const size_t total = static_cast<size_t>(audio_buffer->num_samples);
      const size_t ch = static_cast<size_t>(num_channels);
      const size_t frames = total / ch;
      eng->ProcessCaptured(const_cast<int16_t*>(audio_buffer->data), frames, sample_rate, ch);
    }
  }
}

void __fastcall Hook_OnLocalCapture(void* subsystem, const void* player_name_fstr,
                                    FSampleView* audio_buffer, int32_t sample_rate,
                                    int32_t num_channels) {
  __try {
    OnLocalCaptureImpl(audio_buffer, sample_rate, num_channels);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  if (g_orig_local_capture) {
    g_orig_local_capture(subsystem, player_name_fstr, audio_buffer, sample_rate, num_channels);
  }
}

#endif  // _WIN32

}  // namespace

UweVoiceBridge::~UweVoiceBridge() {
  Shutdown();
}

bool UweVoiceBridge::Init(const Config& /*cfg*/, EngineState* state) {
  {
    std::lock_guard<std::mutex> lock(g_bridge_mu);
    g_engine = state;
  }
  state_ = state;
  if (hooks_installed_) {
    return true;
  }

#ifdef _WIN32
  HMODULE exe = GetModuleHandleW(nullptr);
  if (!exe) {
    Log("UweVoiceBridge: GetModuleHandleW(nullptr) failed");
    return false;
  }
  auto* base = reinterpret_cast<uint8_t*>(exe);

  // Instruction prologues from Subnautica2-Win64-Shipping.exe (UE 5.7.4 CL 141370).
  // The first 15/16 bytes are also the detour's stolen bytes, so they are checked before patching.
  static const uint8_t kSigTickClients[] = {
      0x4C, 0x8B, 0xDC, 0x55, 0x41, 0x56, 0x41, 0x57,
      0x48, 0x81, 0xEC, 0xC0, 0x00, 0x00, 0x00,
      0x48, 0x8B, 0xA9, 0xA8, 0x00, 0x00, 0x00};
  static const uint8_t kSigWriteSamples[] = {
      0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18,
      0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x41, 0x54, 0x41, 0x55,
      0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x40,
      0x48, 0x8B, 0xF9, 0x41, 0x8B, 0xD9, 0x48, 0x83, 0xC1, 0x78};
  static const uint8_t kSigUpdate3D[] = {
      0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20,
      0x55, 0x48, 0x8D, 0x6C, 0x24, 0xA9, 0x48, 0x81, 0xEC, 0xD0, 0x00, 0x00, 0x00};
  static const uint8_t kSigOnLocalCapture[] = {
      0x48, 0x83, 0xEC, 0x38, 0x48, 0x63, 0x81, 0xB0, 0x00, 0x00, 0x00,
      0x33, 0xD2, 0x85, 0xC0, 0x0F, 0x8E, 0xBA, 0x00, 0x00, 0x00};

  auto resolve_fn = [&](uintptr_t rva, const uint8_t* sig, size_t sig_len) -> uint8_t* {
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic == IMAGE_DOS_SIGNATURE) {
      auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
      if (nt->Signature == IMAGE_NT_SIGNATURE && rva + sig_len < nt->OptionalHeader.SizeOfImage) {
        uint8_t* cand = base + rva;
        if (std::memcmp(cand, sig, sig_len) == 0) {
          return cand;
        }
      }
    }
    return FindPatternInModule(exe, sig, sig_len);
  };

  uint8_t* fn_tick = resolve_fn(kRvaTickClients, kSigTickClients, sizeof(kSigTickClients));
  uint8_t* fn_write = resolve_fn(kRvaWriteSamples, kSigWriteSamples, sizeof(kSigWriteSamples));
  uint8_t* fn_3d = resolve_fn(kRvaUpdate3DAttributes, kSigUpdate3D, sizeof(kSigUpdate3D));
  uint8_t* fn_cap = resolve_fn(kRvaOnLocalCapture, kSigOnLocalCapture, sizeof(kSigOnLocalCapture));

  if (!fn_tick || !fn_write || !fn_3d) {
    Log("UweVoiceBridge: UWEVoiceChat signatures not found in current module (standalone host/test?)");
    return false;
  }

  const bool ok_tick = g_detour_tick.Install(
      fn_tick, reinterpret_cast<void*>(&Hook_TickClients), 15, kSigTickClients, 15,
      reinterpret_cast<void**>(&g_orig_tick_clients));
  const bool ok_write = g_detour_write.Install(
      fn_write, reinterpret_cast<void*>(&Hook_WriteSamples), 15, kSigWriteSamples, 15,
      reinterpret_cast<void**>(&g_orig_write_samples));
  const bool ok_3d = g_detour_3d.Install(
      fn_3d, reinterpret_cast<void*>(&Hook_Update3DAttributes), 16, kSigUpdate3D, 16,
      reinterpret_cast<void**>(&g_orig_update_3d));
  bool ok_cap = false;
  if (fn_cap) {
    ok_cap = g_detour_capture.Install(
        fn_cap, reinterpret_cast<void*>(&Hook_OnLocalCapture), 15, kSigOnLocalCapture, 15,
        reinterpret_cast<void**>(&g_orig_local_capture));
  }

  hooks_installed_ = ok_tick && ok_write && ok_3d;
  Log("UweVoiceBridge: hooked native UWEVoiceChat (tick=%d write=%d 3d=%d capture=%d)",
      ok_tick ? 1 : 0, ok_write ? 1 : 0, ok_3d ? 1 : 0, ok_cap ? 1 : 0);
  return hooks_installed_;
#else
  return false;
#endif
}

void UweVoiceBridge::Shutdown() {
#ifdef _WIN32
  g_detour_capture.Remove();
  g_detour_3d.Remove();
  g_detour_write.Remove();
  g_detour_tick.Remove();
#endif
  hooks_installed_ = false;
  std::lock_guard<std::mutex> lock(g_bridge_mu);
  g_engine = nullptr;
  g_last_subsystem = nullptr;
  g_input_to_uid.clear();
  g_members.clear();
}

void UweVoiceBridge::Tick() {
  // Audio and client state are driven directly by Hook_TickClients / Hook_WriteSamples / Hook_OnLocalCapture.
}

void UweVoiceBridge::OnLocalRadioChanged(int radio_flags) {
#ifdef _WIN32
  std::lock_guard<std::mutex> lock(g_bridge_mu);
  if (!g_last_subsystem || !g_engine) {
    return;
  }
  auto* sub = static_cast<uint8_t*>(g_last_subsystem);
  if (g_engine->SelfMute()) {
    sub[kSubsysOffLocalMuted] = 1;
  } else if ((radio_flags & PV_RADIO_TX) != 0) {
    sub[kSubsysOffLocalMuted] = 0;
  }
#else
  (void)radio_flags;
#endif
}

void UweVoiceBridge::SetSelfMute(bool muted) {
#ifdef _WIN32
  std::lock_guard<std::mutex> lock(g_bridge_mu);
  if (!g_last_subsystem) {
    return;
  }
  auto* sub = static_cast<uint8_t*>(g_last_subsystem);
  sub[kSubsysOffLocalMuted] = muted ? 1 : 0;
#else
  (void)muted;
#endif
}

void UweVoiceBridge::SetLocalSteamName(const std::string& steam_name) {
  std::lock_guard<std::mutex> lock(g_bridge_mu);
  g_fallback_steam_name = steam_name;
}

void UweVoiceBridge::SetInWorld(bool in_world) {
  if (!in_world) {
    std::lock_guard<std::mutex> lock(g_bridge_mu);
    g_last_subsystem = nullptr;
    g_input_to_uid.clear();
    g_members.clear();
  }
}

std::string UweVoiceBridge::LocalPlayerName() const {
  std::lock_guard<std::mutex> lock(g_bridge_mu);
  if (!g_local_pretty_name.empty()) {
    return g_local_pretty_name;
  }
  return g_fallback_steam_name;
}

std::vector<NativeVoiceMember> UweVoiceBridge::Members() const {
  std::lock_guard<std::mutex> lock(g_bridge_mu);
  return g_members;
}

std::string UweVoiceBridge::Status() const {
  std::lock_guard<std::mutex> lock(g_bridge_mu);
  char buf[256];
  std::snprintf(buf, sizeof(buf), "uwe_hooks=%d subsys=%s clients=%zu rx_cb=%llu tx_cb=%llu ticks=%llu",
                hooks_installed_ ? 1 : 0, g_last_subsystem ? "active" : "waiting",
                g_members.size(), static_cast<unsigned long long>(g_rx_callbacks),
                static_cast<unsigned long long>(g_tx_callbacks),
                static_cast<unsigned long long>(g_tick_count));
  return std::string(buf);
}

}  // namespace pv
