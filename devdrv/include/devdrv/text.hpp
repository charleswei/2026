#pragma once

#include <cctype>
#include <string>

namespace devdrv {

inline std::string Trim(const std::string& text) {
  std::size_t begin = 0;
  while (begin < text.size() &&
         std::isspace(static_cast<unsigned char>(text[begin]))) {
    ++begin;
  }
  std::size_t end = text.size();
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(text[end - 1]))) {
    --end;
  }
  return text.substr(begin, end - begin);
}

inline char AsciiUpperChar(char ch) {
  return static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
}

inline std::string AsciiUpper(std::string text) {
  for (char& ch : text) {
    ch = AsciiUpperChar(ch);
  }
  return text;
}

inline bool AsciiEqual(const std::string& left, const std::string& right) {
  if (left.size() != right.size()) {
    return false;
  }
  for (std::size_t i = 0; i < left.size(); ++i) {
    if (AsciiUpperChar(left[i]) != AsciiUpperChar(right[i])) {
      return false;
    }
  }
  return true;
}

}  // namespace devdrv
