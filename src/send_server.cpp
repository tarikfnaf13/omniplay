#include "send_server.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <random>

#include "systems.hpp"
#include "utf8.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
using socklen = int;
#define CLOSESOCK closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using socklen = socklen_t;
#define CLOSESOCK close
#endif

namespace fs = std::filesystem;

namespace op {
namespace {

// The upload page: pick or drop files, each is sent with PUT /<code>/upload?name=... and a progress bar.
constexpr const char* kPage = R"HTML(<!doctype html>
<html lang="tr"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>OmniPlay'e oyun gönder</title>
<style>
body{margin:0;font-family:system-ui,sans-serif;background:#050824;color:#f0f4ff;display:flex;justify-content:center}
main{width:min(560px,100%);padding:28px 20px}
h1{font-size:1.5rem;margin:0 0 6px}p{color:#a9b5e3;margin:0 0 18px}
label{display:block;border:2px dashed #4f74ff;border-radius:14px;padding:34px 16px;text-align:center;font-weight:700;cursor:pointer}
label.over{background:#10195a}input{display:none}
.f{margin-top:12px;background:#0d1442;border-radius:10px;padding:10px 12px}
.f b{display:block;font-size:.92rem;overflow-wrap:anywhere}.bar{height:6px;background:#1e2860;border-radius:3px;margin-top:8px}
.bar i{display:block;height:100%;width:0;background:#8fd0ff;border-radius:3px}.ok i{background:#78e696}.err i{background:#ff7a70}
small{display:block;color:#a9b5e3;margin-top:22px}
</style></head><body><main>
<h1>OmniPlay'e oyun gönder</h1>
<p>Oyun dosyalarını seç; televizyondaki / bilgisayardaki OmniPlay kütüphanesine eklenir.</p>
<label id="drop">Dosya seç ya da buraya bırak<input id="pick" type="file" multiple></label>
<div id="list"></div>
<small>NES, SNES, Game Boy / Color / Advance, Mega Drive, Master System, Game Gear, PC Engine, PS1 (.cue + .bin, .chd, .pbp), N64, Atari, Neo Geo Pocket, WonderSwan ve diğerleri.
BIOS isteyen konsollar için kendi BIOS dosyanı da buradan gönderebilirsin (ör. neogeo.zip, bios_CD_U.bin).
OmniPlay oyun içermez; yalnızca sahip olduğun oyunların yedeklerini gönder.</small>
</main><script>
const list=document.getElementById('list'),drop=document.getElementById('drop');let queue=Promise.resolve();
function send(file){const row=document.createElement('div');row.className='f';row.innerHTML='<b></b><div class="bar"><i></i></div>';
row.querySelector('b').textContent=file.name;list.prepend(row);const bar=row.querySelector('i');
queue=queue.then(()=>new Promise(done=>{const x=new XMLHttpRequest();x.open('PUT','upload?name='+encodeURIComponent(file.name));
x.upload.onprogress=e=>{if(e.lengthComputable)bar.style.width=(100*e.loaded/e.total)+'%'};
x.onload=()=>{row.classList.add(x.status==200?'ok':'err');bar.style.width='100%';if(x.status!=200)row.querySelector('b').textContent+=' — '+x.responseText;done()};
x.onerror=()=>{row.classList.add('err');row.querySelector('b').textContent+=' — bağlantı koptu';done()};x.send(file)}))}
document.getElementById('pick').onchange=e=>{[...e.target.files].forEach(send);e.target.value=''};
drop.ondragover=e=>{e.preventDefault();drop.classList.add('over')};drop.ondragleave=()=>drop.classList.remove('over');
drop.ondrop=e=>{e.preventDefault();drop.classList.remove('over');[...e.dataTransfer.files].forEach(send)};
</script></body></html>)HTML";

bool send_all(intptr_t s, const std::string& data) {
  size_t sent = 0;
  while (sent < data.size()) {
    int n = ::send(static_cast<decltype(socket(0, 0, 0))>(s), data.data() + sent, static_cast<int>(data.size() - sent), 0);
    if (n <= 0) return false;
    sent += static_cast<size_t>(n);
  }
  return true;
}

void reply(intptr_t s, int code, const char* status, const std::string& type, const std::string& body) {
  send_all(s, "HTTP/1.1 " + std::to_string(code) + " " + status + "\r\nContent-Type: " + type +
                  "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + body);
}

}  // namespace

SendServer::~SendServer() { stop(); }

std::string SendServer::url_decode(std::string_view s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
        std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
      out += static_cast<char>(std::stoi(std::string(s.substr(i + 1, 2)), nullptr, 16));
      i += 2;
    } else {
      out += s[i] == '+' ? ' ' : s[i];
    }
  }
  return out;
}

std::string SendServer::safe_game_name(std::string_view raw) {
  std::string name(raw);
  if (auto slash = name.find_last_of("/\\"); slash != std::string::npos) name = name.substr(slash + 1);
  std::string clean;
  for (unsigned char c : name) clean += (c < 32 || std::strchr("<>:\"|?*", c)) ? '_' : static_cast<char>(c);
  while (!clean.empty() && (clean.front() == '.' || clean.front() == ' ')) clean.erase(clean.begin());
  while (!clean.empty() && (clean.back() == '.' || clean.back() == ' ')) clean.pop_back();
  if (clean.empty() || clean.size() > 200) return "";
  if (!system_file_name(clean).empty()) return clean;  // the player's own BIOS: the app moves it to its system folder
  std::string ext = fold_tr(path_to_utf8(path_from_utf8(clean).extension()));
  // Game files, plus what travels with them: PS1 tracks (.bin) and translation patches (.ips).
  if (!system_for_extension(ext) && ext != ".bin" && ext != ".ips") return "";
  return clean;
}

std::string SendServer::random_code() {
  static const char kChars[] = "abcdefghjkmnpqrstuvwxyz23456789";
  std::random_device rd;
  std::string code;
  for (int i = 0; i < 6; ++i) code += kChars[rd() % (sizeof kChars - 1)];
  return code;
}

std::string SendServer::local_ip() {
  // "Connect" a UDP socket towards a public address: no packet is sent, but the OS picks the LAN interface.
  auto s = socket(AF_INET, SOCK_DGRAM, 0);
  std::string ip = "127.0.0.1";
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(53);
  inet_pton(AF_INET, "8.8.8.8", &to.sin_addr);
  if (connect(s, reinterpret_cast<sockaddr*>(&to), sizeof to) == 0) {
    sockaddr_in me{};
    socklen len = sizeof me;
    if (getsockname(s, reinterpret_cast<sockaddr*>(&me), &len) == 0) {
      char buf[INET_ADDRSTRLEN] = {};
      if (inet_ntop(AF_INET, &me.sin_addr, buf, sizeof buf)) ip = buf;
    }
  }
  CLOSESOCK(s);
  return ip;
}

bool SendServer::start(const fs::path& dir, int port) {
  stop();
#if defined(_WIN32)
  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
  dir_ = dir;
  std::error_code ec;
  fs::create_directories(dir_, ec);
  code_ = random_code();
  {
    std::lock_guard lock(mu_);
    received_.clear();
    current_.clear();
  }
  auto s = socket(AF_INET, SOCK_STREAM, 0);
  int yes = 1;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof yes);
  for (int p = port; p < port + 20; ++p) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(static_cast<uint16_t>(p));
    if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0 && listen(s, 4) == 0) {
      port_ = p;
      listener_ = static_cast<intptr_t>(s);
      running_ = true;
      worker_ = std::thread([this] { loop(); });
      return true;
    }
  }
  CLOSESOCK(s);
  return false;
}

void SendServer::stop() {
  running_ = false;
  if (worker_.joinable()) worker_.join();
  if (listener_ != -1) CLOSESOCK(static_cast<decltype(socket(0, 0, 0))>(listener_));
  listener_ = -1;
}

std::string SendServer::url() const { return "http://" + local_ip() + ":" + std::to_string(port_) + "/" + code_ + "/"; }

std::vector<std::string> SendServer::received() const {
  std::lock_guard lock(mu_);
  return received_;
}

std::string SendServer::current() const {
  std::lock_guard lock(mu_);
  return current_;
}

void SendServer::loop() {
  auto ls = static_cast<decltype(socket(0, 0, 0))>(listener_);
  while (running_) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(ls, &set);
    timeval tv{0, 200000};  // wake up 5 times a second to notice stop()
    if (select(static_cast<int>(ls) + 1, &set, nullptr, nullptr, &tv) <= 0) continue;
    auto c = accept(ls, nullptr, nullptr);
    if (c == static_cast<decltype(c)>(-1)) continue;
    serve(static_cast<intptr_t>(c));
    CLOSESOCK(c);
  }
}

void SendServer::serve(intptr_t client) {
  auto c = static_cast<decltype(socket(0, 0, 0))>(client);
#if defined(_WIN32)
  DWORD ms = 30000;  // a phone that goes to sleep mid-upload must not block the server forever
  setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms);
#else
  timeval tv{30, 0};
  setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
  // Request line and headers.
  std::string head;
  char buf[65536];
  size_t header_end = std::string::npos;
  while (header_end == std::string::npos && head.size() < 16384) {
    int n = recv(c, buf, sizeof buf, 0);
    if (n <= 0) return;
    head.append(buf, static_cast<size_t>(n));
    header_end = head.find("\r\n\r\n");
  }
  if (header_end == std::string::npos) return reply(client, 400, "Bad Request", "text/plain", "bad request");
  std::string body_start = head.substr(header_end + 4);
  head.resize(header_end);
  std::string method = head.substr(0, head.find(' '));
  size_t p1 = head.find(' ') + 1, p2 = head.find(' ', p1);
  std::string target = head.substr(p1, p2 - p1);
  std::string prefix = "/" + code_ + "/";
  if (!target.starts_with(prefix)) return reply(client, 404, "Not Found", "text/plain", "not found");
  std::string rest = target.substr(prefix.size());

  if (method == "GET" && (rest.empty() || rest == "index.html"))
    return reply(client, 200, "OK", "text/html; charset=utf-8", kPage);
  if (method != "PUT" || !rest.starts_with("upload?name=")) return reply(client, 404, "Not Found", "text/plain", "not found");

  std::string name = safe_game_name(url_decode(rest.substr(12)));
  if (name.empty()) return reply(client, 415, "Unsupported", "text/plain; charset=utf-8", "desteklenmeyen dosya türü");
  uint64_t length = 0;
  std::string lower = head;
  std::ranges::transform(lower, lower.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  if (auto at = lower.find("\r\ncontent-length:"); at != std::string::npos) length = std::stoull(lower.substr(at + 17));
  if (!length) return reply(client, 411, "Length Required", "text/plain", "length required");

  fs::path part = dir_ / path_from_utf8(name + ".part");
  std::ofstream out(part, std::ios::binary | std::ios::trunc);
  {
    std::lock_guard lock(mu_);
    current_ = name;
  }
  uint64_t got = body_start.size();
  out.write(body_start.data(), static_cast<std::streamsize>(body_start.size()));
  while (got < length && running_) {
    int n = recv(c, buf, static_cast<int>(std::min<uint64_t>(sizeof buf, length - got)), 0);
    if (n <= 0) break;
    out.write(buf, n);
    got += static_cast<uint64_t>(n);
    progress_ = static_cast<float>(static_cast<double>(got) / static_cast<double>(length));
  }
  out.close();
  {
    std::lock_guard lock(mu_);
    current_.clear();
  }
  progress_ = 0;
  std::error_code ec;
  if (got != length || !out) {
    fs::remove(part, ec);
    return reply(client, 500, "Error", "text/plain; charset=utf-8", "dosya yarım kaldı");
  }
  fs::rename(part, dir_ / path_from_utf8(name), ec);
  if (ec) return reply(client, 500, "Error", "text/plain; charset=utf-8", "kaydedilemedi");
  {
    std::lock_guard lock(mu_);
    received_.push_back(name);
  }
  ++new_files_;
  reply(client, 200, "OK", "application/json", "{\"ok\":true}");
}

}  // namespace op
