#include "net.hpp"
#include "platform.hpp"

#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>

#include "sha256.hpp"
#include "utf8.hpp"
#include "zip.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

namespace op {

bool http_get(const std::string& url, std::vector<uint8_t>& out, std::string& error, std::atomic<float>* progress) {
  out.clear();
  std::u32string u32 = utf8_decode(url);
  std::wstring wurl(u32.begin(), u32.end());
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof uc;
  wchar_t host[256], path[2048];
  uc.lpszHostName = host;
  uc.dwHostNameLength = 256;
  uc.lpszUrlPath = path;
  uc.dwUrlPathLength = 2048;
  if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
    error = "Geçersiz adres";
    return false;
  }
  HINTERNET s = WinHttpOpen(L"OmniPlay-Native", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
  HINTERNET c = s ? WinHttpConnect(s, host, uc.nPort, 0) : nullptr;
  HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                  : nullptr;
  bool ok = false;
  if (r) {
    WinHttpSetTimeouts(r, 10000, 10000, 30000, 60000);
    if (WinHttpSendRequest(r, L"Accept: application/vnd.github+json, */*\r\n", static_cast<DWORD>(-1), nullptr, 0, 0, 0) &&
        WinHttpReceiveResponse(r, nullptr)) {
      DWORD status = 0, len = sizeof status;
      WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &len, nullptr);
      DWORD total = 0;
      len = sizeof total;
      WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &total, &len, nullptr);
      if (status == 200) {
        for (;;) {
          DWORD avail = 0;
          if (!WinHttpQueryDataAvailable(r, &avail)) break;
          if (!avail) {
            ok = true;
            break;
          }
          size_t at = out.size();
          out.resize(at + avail);
          DWORD got = 0;
          if (!WinHttpReadData(r, out.data() + at, avail, &got)) break;
          out.resize(at + got);
          if (progress && total) progress->store(static_cast<float>(out.size()) / static_cast<float>(total));
        }
        if (!ok) error = "Bağlantı koptu";
      } else {
        error = "Sunucu yanıtı: " + std::to_string(status);
      }
    } else {
      error = "İnternete bağlanılamadı (" + std::to_string(GetLastError()) + ")";
    }
  } else {
    error = "İnternete bağlanılamadı";
  }
  if (r) WinHttpCloseHandle(r);
  if (c) WinHttpCloseHandle(c);
  if (s) WinHttpCloseHandle(s);
  return ok;
}

}  // namespace op

#elif defined(__ANDROID__) || defined(OP_IOS)

namespace op {
bool http_get(const std::string&, std::vector<uint8_t>& out, std::string& error, std::atomic<float>*) {
  out.clear();
  error = "Bu platformda indirme yok";  // the Android and iOS apps carry their cores
  return false;
}
}  // namespace op

#else  // Linux, macOS: libcurl

#include <curl/curl.h>

namespace op {
namespace {
size_t on_data(char* p, size_t size, size_t n, void* user) {
  auto* out = static_cast<std::vector<uint8_t>*>(user);
  out->insert(out->end(), p, p + size * n);
  return size * n;
}
int on_progress(void* user, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) {
  if (user && total > 0) static_cast<std::atomic<float>*>(user)->store(static_cast<float>(now) / static_cast<float>(total));
  return 0;
}
}  // namespace

bool http_get(const std::string& url, std::vector<uint8_t>& out, std::string& error, std::atomic<float>* progress) {
  out.clear();
  CURL* c = curl_easy_init();
  if (!c) {
    error = "İnternete bağlanılamadı";
    return false;
  }
  curl_easy_setopt(c, CURLOPT_URL, url.c_str());
  curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(c, CURLOPT_USERAGENT, "OmniPlay-Native");
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &out);
  curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
  curl_easy_setopt(c, CURLOPT_XFERINFODATA, progress);
  CURLcode rc = curl_easy_perform(c);
  long status = 0;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
  curl_easy_cleanup(c);
  if (rc != CURLE_OK) {
    error = std::string("İnternete bağlanılamadı (") + curl_easy_strerror(rc) + ")";
    return false;
  }
  if (status != 200) {
    error = "Sunucu yanıtı: " + std::to_string(status);
    return false;
  }
  return true;
}
}  // namespace op

#endif

namespace op {

std::string buildbot_url(const std::string& core_file) {
  const std::string base = "https://buildbot.libretro.com/nightly/";
#if defined(_WIN32)
  return base + "windows/x86_64/latest/" + core_file + ".zip";
#elif defined(__APPLE__) && defined(__aarch64__)
  return base + "apple/osx/arm64/latest/" + core_file + ".zip";
#elif defined(__APPLE__)
  return base + "apple/osx/x86_64/latest/" + core_file + ".zip";
#else
  return base + "linux/x86_64/latest/" + core_file + ".zip";
#endif
}

bool download_system_files(const std::string& pack, const std::filesystem::path& system_dir, std::string& error,
                           std::atomic<float>* progress) {
  std::vector<uint8_t> zip;
  if (!http_get("https://buildbot.libretro.com/assets/system/" + pack, zip, error, progress)) return false;
  return unzip_all(zip, system_dir, error);
}

bool download_emulator(const std::string& system_code, const std::filesystem::path& dir, std::filesystem::path& exe,
                       std::string& error, std::atomic<float>* progress) {
  namespace fs = std::filesystem;
#if defined(_WIN32)
  struct Emu { const char* repo; const char* must_end; const char* must_not; const char* exe; const char* name; };
  Emu e{};
  if (system_code == "WIIU") e = {"cemu-project/Cemu", "-windows-x64.zip", "", "Cemu.exe", "Cemu"};
  else if (system_code == "XBOX") e = {"xemu-project/xemu", "-windows-x86_64.zip", "dbg", "xemu.exe", "xemu"};
  else if (system_code == "X360") e = {"xenia-canary/xenia-canary-releases", "windows_.zip", "", "xenia_canary.exe", "Xenia"};
  else {
    error = "Bu sistem için emülatör tanımlı değil";
    return false;
  }
  std::vector<uint8_t> body;
  if (!http_get(std::string("https://api.github.com/repos/") + e.repo + "/releases/latest", body, error)) return false;
  std::string url;
  try {
    auto j = nlohmann::json::parse(body.begin(), body.end());
    for (const auto& a : j.at("assets")) {
      std::string n = a.at("name");
      if (n.ends_with(e.must_end) && (!*e.must_not || n.find(e.must_not) == std::string::npos)) url = a.at("browser_download_url");
    }
  } catch (const std::exception&) {
    error = std::string(e.name) + " sürüm bilgisi okunamadı";
    return false;
  }
  if (url.empty()) {
    error = std::string(e.name) + " indirme dosyası bulunamadı";
    return false;
  }
  std::vector<uint8_t> zip;
  if (!http_get(url, zip, error, progress)) return false;
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (!unzip_all(zip, dir, error)) return false;
  exe.clear();
  for (const auto& entry : fs::recursive_directory_iterator(dir, ec))
    if (entry.is_regular_file(ec) && path_to_utf8(entry.path().filename()) == e.exe) {
      exe = entry.path();
      break;
    }
  if (exe.empty()) {
    error = std::string(e.name) + " dosyası arşivde bulunamadı";
    return false;
  }
  return true;
#else
  (void)system_code, (void)dir, (void)exe, (void)progress;
  error = "Bu sistemde emülatörü kendin kur";
  return false;
#endif
}

bool download_rpcs3(const std::filesystem::path& dir, std::filesystem::path& exe, std::string& error,
                    std::atomic<float>* progress) {
  namespace fs = std::filesystem;
#if defined(_WIN32)
  const char* repo = "RPCS3/rpcs3-binaries-win";
  const char* suffix = "_win64_msvc.7z";
#elif defined(__linux__) && !defined(__ANDROID__)
  const char* repo = "RPCS3/rpcs3-binaries-linux";
  const char* suffix = "_linux64.AppImage";
#else
  (void)dir, (void)exe, (void)progress;
  error = "Bu sistemde RPCS3'ü rpcs3.net'ten kendin kur";
  return false;
#endif
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
  std::vector<uint8_t> body;
  if (!http_get(std::string("https://api.github.com/repos/") + repo + "/releases/latest", body, error)) return false;
  std::string url, sha_url, name;
  try {
    auto j = nlohmann::json::parse(body.begin(), body.end());
    for (const auto& a : j.at("assets")) {
      std::string n = a.at("name");
      if (n.ends_with(suffix)) url = a.at("browser_download_url"), name = n;
      if (n.ends_with(std::string(suffix) + ".sha256")) sha_url = a.at("browser_download_url");
    }
  } catch (const std::exception&) {
    error = "RPCS3 sürüm bilgisi okunamadı";
    return false;
  }
  if (url.empty()) {
    error = "RPCS3 indirme dosyası bulunamadı";
    return false;
  }
  std::vector<uint8_t> file, sha;
  if (!http_get(url, file, error, progress)) return false;
  if (!sha_url.empty()) {  // the release lists "<hex> *<file>"
    if (!http_get(sha_url, sha, error)) return false;
    std::string want(sha.begin(), sha.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(64, sha.size())));
    for (char& c : want) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (want != sha256_hex(file.data(), file.size())) {
      error = "RPCS3 dosyası doğrulanamadı (SHA-256 tutmadı)";
      return false;
    }
  }
  std::error_code ec;
  fs::create_directories(dir, ec);
  fs::path archive = dir / path_from_utf8(name);
  {
    std::ofstream f(archive, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    if (!f) {
      error = "RPCS3 kaydedilemedi";
      return false;
    }
  }
#if defined(_WIN32)
  // Windows 10/11's own tar (libarchive) reads .7z, so no extra unpacker is needed.
  std::string tar = path_to_utf8(fs::path(SDL_getenv("SystemRoot") ? SDL_getenv("SystemRoot") : "C:\\Windows") / "System32" / "tar.exe");
  std::string arch = path_to_utf8(archive), out = path_to_utf8(dir);
  const char* args[] = {tar.c_str(), "-xf", arch.c_str(), "-C", out.c_str(), nullptr};
  SDL_Process* p = SDL_CreateProcess(args, false);
  int code = -1;
  if (p) {
    SDL_WaitProcess(p, true, &code);
    SDL_DestroyProcess(p);
  }
  fs::remove(archive, ec);
  exe = dir / "rpcs3.exe";
  if (code != 0 || !fs::is_regular_file(exe, ec)) {
    error = "RPCS3 açılamadı (tar)";
    return false;
  }
#else
  fs::permissions(archive, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                               fs::perms::others_read | fs::perms::others_exec, ec);
  exe = archive;
#endif
  return true;
#endif
}

bool download_core(const std::string& core_file, const std::filesystem::path& dir, std::string& error,
                   std::atomic<float>* progress) {
  namespace fs = std::filesystem;
  std::vector<uint8_t> zip, lib;
  if (!http_get(buildbot_url(core_file), zip, error, progress)) return false;
  if (!unzip_file(zip, core_file, lib)) {
    error = "İndirilen dosya bozuk";
    return false;
  }
  std::error_code ec;
  fs::create_directories(dir, ec);
  fs::path part = dir / path_from_utf8(core_file + ".part");
  {
    std::ofstream f(part, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(lib.data()), static_cast<std::streamsize>(lib.size()));
    if (!f) {
      error = "Çekirdek kaydedilemedi";
      return false;
    }
  }
  fs::rename(part, dir / path_from_utf8(core_file), ec);  // whole file or nothing
  if (ec) error = "Çekirdek kaydedilemedi";
  return !ec;
}

}  // namespace op
