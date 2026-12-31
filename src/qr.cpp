#include "qr.hpp"

#include <ZXing/BarcodeFormat.h>
#include <ZXing/CreateBarcode.h>
#include <ZXing/ImageView.h>
#include <ZXing/ReadBarcode.h>
#include <ZXing/ReaderOptions.h>
#include <ZXing/WriteBarcode.h>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace egopay {

namespace {

struct RgbaImage {
  std::vector<unsigned char> px;
  int w = 0;
  int h = 0;
};

// 将源 RGBA 以 Over 方式合成到不透明白底，并在四周补白边。
// margin = max(8, shortSide / ratioDiv)，对齐 Go addQuietZone。
RgbaImage addQuietZone(const unsigned char *src, int w, int h, int ratioDiv) {
  int shortSide = std::min(w, h);
  int margin = std::max(8, shortSide / ratioDiv);
  int nw = w + 2 * margin;
  int nh = h + 2 * margin;

  RgbaImage out;
  out.w = nw;
  out.h = nh;
  out.px.assign(static_cast<size_t>(nw) * nh * 4, 255);

  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const unsigned char *sp = src + (static_cast<size_t>(y) * w + x) * 4;
      unsigned char *dp =
          out.px.data() +
          (static_cast<size_t>(y + margin) * nw + (x + margin)) * 4;
      int a = sp[3];
      for (int c = 0; c < 3; ++c) {
        int v = (static_cast<int>(sp[c]) * a + 255 * (255 - a)) / 255;
        dp[c] = static_cast<unsigned char>(v);
      }
      dp[3] = 255;
    }
  }
  return out;
}

// 最近邻整数倍放大，保持二维码边缘锐利。
RgbaImage scaleNearest(const unsigned char *src, int w, int h, int factor) {
  RgbaImage out;
  out.w = w * factor;
  out.h = h * factor;
  out.px.resize(static_cast<size_t>(out.w) * out.h * 4);

  for (int y = 0; y < out.h; ++y) {
    int sy = std::min(h - 1, y / factor);
    for (int x = 0; x < out.w; ++x) {
      int sx = std::min(w - 1, x / factor);
      const unsigned char *sp = src + (static_cast<size_t>(sy) * w + sx) * 4;
      unsigned char *dp =
          out.px.data() + (static_cast<size_t>(y) * out.w + x) * 4;
      for (int c = 0; c < 4; ++c) dp[c] = sp[c];
    }
  }
  return out;
}

bool decodeOnce(const unsigned char *px, int w, int h, bool tryHarder,
                std::string &text) {
  try {
    ZXing::ImageView view(px, w, h, ZXing::ImageFormat::RGBA);
    ZXing::ReaderOptions options;
    options.setFormats(ZXing::BarcodeFormat::QRCode);
    options.setTryHarder(tryHarder);
    ZXing::Barcode result = ZXing::ReadBarcode(view, options);
    if (result.isValid()) {
      text = result.text();
      return true;
    }
  } catch (...) {
    // 交给下一种预处理策略。
  }
  return false;
}

} // namespace

std::string decodeQrImage(const unsigned char *data, std::size_t len) {
  if (!data || len == 0) return "";

  int w = 0, h = 0, channels = 0;
  stbi_uc *img =
      stbi_load_from_memory(data, static_cast<int>(len), &w, &h, &channels, 4);
  if (!img || w <= 0 || h <= 0) {
    if (img) stbi_image_free(img);
    return "";
  }

  std::string text;
  bool ok = false;

  // 1) 原图 + TRY_HARDER
  ok = decodeOnce(img, w, h, true, text);

  // 2) 补安静区：短边 1/4、1/8（最小 8px）
  if (!ok) {
    for (int div : {4, 8}) {
      RgbaImage padded = addQuietZone(img, w, h, div);
      if (decodeOnce(padded.px.data(), padded.w, padded.h, true, text)) {
        ok = true;
        break;
      }
    }
  }

  // 3) 2 倍最近邻放大后补 1/4 白边
  if (!ok) {
    RgbaImage scaled = scaleNearest(img, w, h, 2);
    RgbaImage padded = addQuietZone(scaled.px.data(), scaled.w, scaled.h, 4);
    ok = decodeOnce(padded.px.data(), padded.w, padded.h, true, text);
  }

  // 4) 关闭 TRY_HARDER，用基础路径再试
  if (!ok) ok = decodeOnce(img, w, h, false, text);

  stbi_image_free(img);
  return ok ? text : std::string();
}

std::vector<unsigned char> encodeQrPng(const std::string &content,
                                      int targetSize) {
  try {
    ZXing::CreatorOptions creator(ZXing::BarcodeFormat::QRCode);
    ZXing::Barcode barcode = ZXing::CreateBarcodeFromText(content, creator);

    ZXing::WriterOptions writer;
    writer.addQuietZones(true);
    ZXing::Image image = ZXing::WriteBarcodeToImage(barcode, writer);

    int iw = image.width();
    int ih = image.height();
    if (iw <= 0 || ih <= 0) return {};

    // 二维码为纯黑白，取首通道（Lum 为灰度，RGB/RGBA 首通道为 R）。
    std::vector<unsigned char> gray(
        static_cast<size_t>(targetSize) * targetSize);
    for (int y = 0; y < targetSize; ++y) {
      int sy = std::min(ih - 1, y * ih / targetSize);
      for (int x = 0; x < targetSize; ++x) {
        int sx = std::min(iw - 1, x * iw / targetSize);
        const uint8_t *p = image.data(sx, sy);
        gray[static_cast<size_t>(y) * targetSize + x] = p ? p[0] : 255;
      }
    }

    int pngLen = 0;
    unsigned char *png = stbi_write_png_to_mem(
        gray.data(), targetSize, targetSize, targetSize, 1, &pngLen);
    if (!png || pngLen <= 0) {
      if (png) STBIW_FREE(png);
      return {};
    }
    std::vector<unsigned char> result(png, png + pngLen);
    STBIW_FREE(png);
    return result;
  } catch (...) {
    return {};
  }
}

} // namespace egopay
