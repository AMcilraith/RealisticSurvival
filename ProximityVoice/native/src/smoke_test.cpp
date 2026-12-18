#include "proximity_voice_api.h"

#include <cstdio>
#include <cstring>

int main() {
  char status[512];
  const int init_rc = PV_Init(nullptr);
  if (init_rc != 0) {
    std::printf("PV_Init returned %d (continuing smoke path)\n", init_rc);
  }
  PV_GetStatus(status, static_cast<int>(sizeof(status)));
  std::printf("status: %s\n", status);

  PV_SetLocalSteamName("SmokeSteam");
  char discord_name[128] = {};
  PV_GetLocalDiscordName(discord_name, static_cast<int>(sizeof(discord_name)));
  std::printf("local discord name: '%s'\n", discord_name);

  char members[1024] = {};
  const int n = PV_GetLobbyMembers(members, static_cast<int>(sizeof(members)));
  std::printf("lobby members bytes=%d data='%s'\n", n, members);

  PV_SetLocalState(0, 0, 0, PV_ENV_SURFACE, 0);
  PV_SetRemotePose(42, 1000, 0, 0, PV_ENV_SURFACE, 0);
  PV_SetRemotePose(43, 500, 0, 0, PV_ENV_UNDERWATER, 0);
  PV_SetRadio(0);
  PV_Tick();

  PV_GetStatus(status, static_cast<int>(sizeof(status)));
  std::printf("after poses: %s\n", status);

  PV_ClearRemotePose(42);
  PV_Shutdown();
  std::printf("pv_smoke_test ok\n");
  return 0;
}
