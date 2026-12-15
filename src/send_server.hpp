// "Telefondan oyun gönder": a tiny web page on the home network. A phone or PC opens the address (or scans
// its QR code), picks game files, and they land in OmniPlay's games folder. Runs only while its window is
// open; the address carries a random code, so other devices on the network cannot guess it.
#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace op {

class SendServer {
 public:
  ~SendServer();

  /** Starts listening on the first free port from `port`; files are written into `dir`. */
  bool start(const std::filesystem::path& dir, int port = 8080);
  void stop();
  bool running() const { return running_; }

  /** http://<this device's address>:<port>/<code>/ — what the phone opens. */
  std::string url() const;
  int port() const { return port_; }

  /** Names of files received since start (newest last), and the upload in progress. */
  std::vector<std::string> received() const;
  std::string current() const;
  float current_progress() const { return progress_; }
  /** Number of files received since the last call (the app rescans its library when this is > 0). */
  int take_new() { return new_files_.exchange(0); }

  // Pure helpers (unit-tested)
  /** File name safe to store: no folders, no control or reserved characters; "" when not a game file. */
  static std::string safe_game_name(std::string_view raw);
  static std::string url_decode(std::string_view s);
  /** This device's IPv4 address on the local network ("127.0.0.1" when there is none). */
  static std::string local_ip();
  /** 6 random letters/digits that make the address unguessable. */
  static std::string random_code();

 private:
  void loop();
  void serve(intptr_t client);

  std::filesystem::path dir_;
  std::string code_;
  int port_ = 0;
  intptr_t listener_ = -1;
  std::atomic<bool> running_{false};
  std::thread worker_;
  mutable std::mutex mu_;
  std::vector<std::string> received_;
  std::string current_;
  std::atomic<float> progress_{0};
  std::atomic<int> new_files_{0};
};

}  // namespace op
