#include "names.h"

#include <string>

static void replaceAll(std::string& s, const char* from, const char* to) {
  const size_t fl = strlen(from), tl = strlen(to);
  for (size_t p = s.find(from); p != std::string::npos; p = s.find(from, p + tl)) s.replace(p, fl, to);
}

static bool endsWith(const std::string& s, const char* suf) {
  const size_t n = strlen(suf);
  return s.size() > n && s.compare(s.size() - n, n, suf) == 0;
}

String nameKey(const String& in) {
  std::string s(in.c_str());
  replaceAll(s, "\xE2\x80\x99", "'");  // ’
  replaceAll(s, "\xCA\xBC", "'");      // ʼ
  static const char* const prefixes[] = {"м. ", "м.", "смт ", "с-ще ", "с. "};
  for (auto p : prefixes) {
    const size_t n = strlen(p);
    if (s.compare(0, n, p) == 0) {
      s.erase(0, n);
      break;
    }
  }
  const size_t cut = s.find_first_of(" ,(");
  if (cut != std::string::npos) s.resize(cut);
  // Самые длинные окончания первыми (UTF-8, кириллица = 2 байта на букву)
  static const char* const endings[] = {"ський", "цький", "зький", "ська", "цька", "зька",
                                        "ське", "ий", "а", "е"};
  for (auto e : endings) {
    if (endsWith(s, e)) {
      s.resize(s.size() - strlen(e));
      break;
    }
  }
  return String(s.c_str());
}

bool keysMatch(const String& a, const String& b) {
  const size_t n = min(a.length(), b.length());
  if (n < 6) return a == b;  // < 3 кириллических букв — только точное совпадение
  return strncmp(a.c_str(), b.c_str(), n) == 0;
}
