#pragma once

#include <stdint.h>

#ifdef _WIN32
#  ifdef PV_BUILDING_DLL
#    define PV_API __declspec(dllexport)
#  else
#    define PV_API __declspec(dllimport)
#  endif
#else
#  define PV_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define PV_ENV_SURFACE 0
#define PV_ENV_UNDERWATER 1
#define PV_ENV_INTERIOR 2
#define PV_ENV_VEHICLE 3

/* Radio bitflags passed in radio_ptt */
#define PV_RADIO_TX 1
#define PV_RADIO_VEHICLE 2
#define PV_RADIO_BASE 4

/* Returns 0 on success */
PV_API int PV_Init(const char* config_toml_path);
PV_API void PV_Shutdown(void);
PV_API void PV_Tick(void);

PV_API void PV_SetLocalState(double x, double y, double z, int env, int radio_ptt);
PV_API void PV_SetRemotePose(uint64_t discord_user_id, double x, double y, double z, int env,
                             int radio_ptt);
PV_API void PV_ClearRemotePose(uint64_t discord_user_id);
PV_API void PV_SetRadio(int radio_ptt);
PV_API int PV_IsKeyDown(int virtual_key);
PV_API int PV_GetStatus(char* buf, int buf_len);

/*
 * Identity / auto-mapping helpers
 *
 * Lua publishes the local Steam persona; native stores it in Discord lobby
 * member metadata under key "steam_name" so peers can match Steam ↔ Discord.
 *
 * PV_GetLobbyMembers writes UTF-8 lines:
 *   <discord_user_id>\t<discord_display_or_username>\t<steam_name>\n
 * Returns bytes written (excluding NUL), or -1 on error / truncation.
 */
PV_API void PV_SetLocalSteamName(const char* steam_name);
PV_API int PV_GetLocalDiscordName(char* buf, int buf_len);
PV_API int PV_GetLobbyMembers(char* buf, int buf_len);

/* Proton-safe radio PTT poll: 1 = held, 0 = up (uses Win32 GetAsyncKeyState). */
PV_API int PV_PollRadioKey(void);

/* Update radio PTT key at runtime (e.g. "B", "LALT"). */
PV_API void PV_SetRadioKey(const char* key_name);

/* Mute local microphone (Discord SetSelfMute + silence capture). */
PV_API void PV_SetSelfMute(int muted);

/* Join Discord voice lobby only while the local player is in a game world. */
PV_API void PV_SetInWorld(int in_world);

#ifdef __cplusplus
}
#endif
