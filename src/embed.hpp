#pragma once

#include <map>
#include <string>

namespace egopay {

// 由 CMake 生成的 web_blob.cpp 提供：URL 逻辑路径（以 / 开头）-> 文件内容。
const std::map<std::string, std::string> &embeddedWeb();

// 从嵌入资源读取文件；不存在返回 false。
bool loadEmbeddedWeb(const std::string &urlPath, std::string &content);

// 按扩展名返回 Content-Type。
std::string mimeTypeFor(const std::string &path);

} // namespace egopay
