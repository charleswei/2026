#pragma once

#include <string>

namespace devdrv {

void PrepareConsole();
void WriteOut(const std::string& utf8);
void WriteErr(const std::string& utf8);

}  // namespace devdrv
