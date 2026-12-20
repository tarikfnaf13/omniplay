#include "discord.hpp"

#include <chrono>
#include <cstdlib>
#include <cstring>

#include <nlohmann/json.hpp>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace discord {

using nlohmann::json;

std::string frame(uint32_t opcode, const std::string& json_text) {
  std::string out(8, '\0');
  uint32_t len = static_cast<uint32_t>(json_text.size());
  for (int i = 0; i < 4; ++i) {
    out[i] = static_cast<char>(opcode >> (8 * i) & 0xFF);
    out[4 + i] = static_cast<char>(len >> (8 * i) & 0xFF);
  }
  return out + json_text;
}

std::string handshake_json(const std::string& app_id) { return json{{"v", 1}, {"client_id", app_id}}.dump(); }

std::string activity_json(const Activity* a, int64_t pid, int nonce) {
  json args = {{"pid", pid}};
  if (a) {
    json act = {{"assets", {{"large_image", "logo"}, {"large_text", "OmniPlay — ücretsiz retro oyun oynatıcısı"}}}};
    if (!a->details.empty()) act["details"] = a->details.substr(0, 128);
    if (!a->state.empty()) act["state"] = a->state.substr(0, 128);
    if (a->start) act["timestamps"] = {{"start", a->start}};
    args["activity"] = act;
  } else {
    args["activity"] = nullptr;
  }
  return json{{"cmd", "SET_ACTIVITY"}, {"args", args}, {"nonce", std::to_string(nonce)}}.dump();
}

Presence::Presence(std::string app_id) : app_id_(std::move(app_id)), worker_([this] { run(); }) {}

Presence::~Presence() {
  stop_ = true;
  if (worker_.joinable()) worker_.join();
}

void Presence::set(const Activity& a) {
  std::lock_guard lock(mu_);
  want_ = a;
  has_want_ = dirty_ = true;
}

void Presence::clear() {
  std::lock_guard lock(mu_);
  has_want_ = false;
  dirty_ = true;
}

void Presence::run() {
  using namespace std::chrono;
  auto next_try = steady_clock::now();
  int nonce = 0;
#ifdef _WIN32
  const int64_t pid = static_cast<int64_t>(GetCurrentProcessId());
#else
  const int64_t pid = static_cast<int64_t>(getpid());
#endif
  while (!stop_) {
    if (handle_ == -1 && steady_clock::now() >= next_try) {
      if (connect()) {
        std::lock_guard lock(mu_);
        dirty_ = true;  // a fresh connection gets the current activity
      } else {
        next_try = steady_clock::now() + seconds(15);  // Discord not running: look again later
      }
    }
    if (handle_ != -1) {
      Activity a;
      bool has = false, send_now = false;
      {
        std::lock_guard lock(mu_);
        if (dirty_) {
          a = want_;
          has = has_want_;
          dirty_ = false;
          send_now = true;
        }
      }
      if (send_now) {
        bool ok = send(1, activity_json(has ? &a : nullptr, pid, ++nonce)) && read_reply();
        connected_ = ok;
        if (!ok) {
          disconnect();
          std::lock_guard lock(mu_);
          dirty_ = true;
          next_try = steady_clock::now() + seconds(15);
        }
      }
    }
    std::this_thread::sleep_for(milliseconds(250));
  }
  if (handle_ != -1) {
    send(1, activity_json(nullptr, pid, ++nonce));
    disconnect();
  }
}

bool Presence::connect() {
  for (int i = 0; i < 10; ++i) {
#ifdef _WIN32
    std::wstring name = L"\\\\.\\pipe\\discord-ipc-" + std::to_wstring(i);
    HANDLE h = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) continue;
    handle_ = reinterpret_cast<intptr_t>(h);
#else
    const char* dir = nullptr;
    for (const char* var : {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"})
      if ((dir = std::getenv(var))) break;
    std::string path = std::string(dir ? dir : "/tmp") + "/discord-ipc-" + std::to_string(i);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
      close(fd);
      continue;
    }
    handle_ = fd;
#endif
    if (send(0, handshake_json(app_id_)) && read_reply()) return true;  // reply: READY (or an error frame)
    disconnect();
  }
  return false;
}

void Presence::disconnect() {
  if (handle_ == -1) return;
#ifdef _WIN32
  CloseHandle(reinterpret_cast<HANDLE>(handle_));
#else
  close(static_cast<int>(handle_));
#endif
  handle_ = -1;
}

bool Presence::send(uint32_t opcode, const std::string& json_text) {
  std::string f = frame(opcode, json_text);
#ifdef _WIN32
  DWORD written = 0;
  return WriteFile(reinterpret_cast<HANDLE>(handle_), f.data(), static_cast<DWORD>(f.size()), &written, nullptr) &&
         written == f.size();
#else
  return ::write(static_cast<int>(handle_), f.data(), f.size()) == static_cast<ssize_t>(f.size());
#endif
}

bool Presence::read_reply() {
  auto read_all = [&](char* p, size_t n) {
    while (n) {
#ifdef _WIN32
      DWORD got = 0;
      if (!ReadFile(reinterpret_cast<HANDLE>(handle_), p, static_cast<DWORD>(n), &got, nullptr) || !got) return false;
#else
      ssize_t got = ::read(static_cast<int>(handle_), p, n);
      if (got <= 0) return false;
#endif
      p += got;
      n -= static_cast<size_t>(got);
    }
    return true;
  };
  unsigned char head[8];
  if (!read_all(reinterpret_cast<char*>(head), 8)) return false;
  uint32_t op = head[0] | head[1] << 8 | head[2] << 16 | static_cast<uint32_t>(head[3]) << 24;
  uint32_t len = head[4] | head[5] << 8 | head[6] << 16 | static_cast<uint32_t>(head[7]) << 24;
  if (len > (1u << 20)) return false;
  std::string body(len, '\0');
  if (len && !read_all(body.data(), len)) return false;
  return op != 2;  // 2 = CLOSE (e.g. unknown application id)
}

}  // namespace discord
