#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace egopay {

// 生成二维码 PNG（对齐 Go /enQrcode 的 200x200）。失败返回空。
std::vector<unsigned char> encodeQrPng(const std::string &content,
                                       int targetSize = 200);

// 从任意常见图片字节（PNG/JPG/GIF/BMP）识别二维码文本；失败返回空串。
// 内部保留补白边、整数倍放大、关闭 TRY_HARDER 等多级重试。
std::string decodeQrImage(const unsigned char *data, std::size_t len);

} // namespace egopay
