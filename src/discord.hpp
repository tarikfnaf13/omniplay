#pragma once
// Discord Rich Presence over Discord's local IPC (named pipe on Windows, Unix socket on Linux/macOS):
// "Playing OmniPlay — <game> · <console> · 12:34 elapsed". No SDK, no network; does nothing when Discord is not running.
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace discord {

/** Discord application whose name ("OmniPlay") and "logo" art asset the profile shows. */
inline constexpr const char* kAppId = "1582029951538962444";

struct Activity {
  std::string details;     // first line, e.g. the game title
  std::string state;       // second line, e.g. "PlayStation 2"
  int64_t start = 0;       // unix seconds; 0 = no elapsed timer
};

/** One IPC frame: little-endian opcode and payload length, then the JSON payload. */
std::string frame(uint32_t opcode, const std::string& json);
std::string handshake_json(const std::string& app_id);
/** SET_ACTIVITY command; a null activity clears the presence. */
std::string activity_json(const Activity* a, int64_t pid, int nonce);

/** Keeps the latest activity in sync with Discord from a background thread; reconnects when Discord starts later. */
class Presence {
 public:
  explicit Presence(std::string app_id = kAppId);
  ~Presence();
  Presence(const Presence&) = delete;
  Presence& operator=(const Presence&) = delete;
  void set(const Activity& a);
  void clear();
  /** True once Discord accepted the handshake and the last activity was delivered. */
  bool connected() const { return connected_; }

 private:
  void run();
  bool connect();
  void disconnect();
  bool send(uint32_t opcode, const std::string& json);
  bool read_reply();

  std::string app_id_;
  std::mutex mu_;
  Activity want_;
  bool has_want_ = false, dirty_ = false;
  std::atomic<bool> stop_{false}, connected_{false};
  intptr_t handle_ = -1;  // HANDLE on Windows, socket fd elsewhere
  std::thread worker_;
};

}  // namespace discord
