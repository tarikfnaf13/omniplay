// Small UTF-8 helpers: Turkish-aware case folding for search, and std::filesystem paths as UTF-8 strings.
#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace op {

inline std::u32string utf8_decode(std::string_view s) {
  std::u32string out;
  for (size_t i = 0; i < s.size();) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    char32_t cp;
    int n;
    if (c < 0x80) cp = c, n = 1;
    else if ((c >> 5) == 0x6) cp = c & 0x1F, n = 2;
    else if ((c >> 4) == 0xE) cp = c & 0x0F, n = 3;
    else if ((c >> 3) == 0x1E) cp = c & 0x07, n = 4;
    else { out.push_back(U'�'); ++i; continue; }
    if (i + n > s.size()) { out.push_back(U'�'); break; }
    for (int k = 1; k < n; ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
    out.push_back(cp);
    i += n;
  }
  return out;
}

inline std::string utf8_encode(std::u32string_view s) {
  std::string out;
  for (char32_t c : s) {
    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += static_cast<char>(0xC0 | (c >> 6));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      out += static_cast<char>(0xE0 | (c >> 12));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (c >> 18));
      out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return out;
}

/** Upper case for Latin + Turkish letters (i → İ, ı → I, ş → Ş ...). */
inline char32_t upper_tr(char32_t c) {
  switch (c) {
    case U'i': return U'İ';
    case U'ı': return U'I';
    case U'ğ': return U'Ğ';
    case U'ş': return U'Ş';
    case U'ü': return U'Ü';
    case U'ö': return U'Ö';
    case U'ç': return U'Ç';
    default: return (c >= U'a' && c <= U'z') ? c - 32 : c;
  }
}

/** Letters fold to one form so "IŞIK", "ışık" and "isik" all match: dotted/dotless i → i, Turkish letters → ASCII. */
inline char32_t fold_char(char32_t c) {
  switch (c) {
    case U'I': case U'İ': case U'ı': return U'i';
    case U'Ğ': case U'ğ': return U'g';
    case U'Ş': case U'ş': return U's';
    case U'Ü': case U'ü': return U'u';
    case U'Ö': case U'ö': return U'o';
    case U'Ç': case U'ç': return U'c';
    default: return (c >= U'A' && c <= U'Z') ? c + 32 : c;
  }
}

inline std::string fold_tr(std::string_view s) {
  std::u32string u = utf8_decode(s);
  for (auto& c : u) c = fold_char(c);
  return utf8_encode(u);
}

inline bool is_alnum32(char32_t c) {
  return (c >= U'0' && c <= U'9') || (c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z') || c >= 0xC0;
}

inline std::filesystem::path path_from_utf8(std::string_view s) {
  try {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
  } catch (const std::exception&) {
    return std::filesystem::path(std::string(s));  // not UTF-8 (e.g. a legacy code page string): best effort
  }
}

inline std::string path_to_utf8(const std::filesystem::path& p) {
  std::u8string u = p.u8string();
  return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}

}  // namespace op
