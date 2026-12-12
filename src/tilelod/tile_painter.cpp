// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tilelod/tile_painter.hpp"

#include <QByteArray>
#include <cmath>
#include <cstring>

namespace tilelod {

QImage tile_bitmap_to_qimage(TileBitmap const& bitmap)
{
  if (!bitmap.valid()) {
    return {};
  }
  if (bitmap.codec.empty() || bitmap.codec == "rgba8") {
    QImage img(bitmap.width, bitmap.height, QImage::Format_RGBA8888);
    if (img.isNull()) {
      return {};
    }
    size_t const need =
        static_cast<size_t>(bitmap.width) * static_cast<size_t>(bitmap.height) * 4u;
    if (bitmap.bytes.size() < need) {
      return {};
    }
    for (int y = 0; y < bitmap.height; ++y) {
      uchar* dst = img.scanLine(y);
      auto const* src =
          bitmap.bytes.data() + static_cast<size_t>(y * bitmap.width * 4);
      std::memcpy(dst, src, static_cast<size_t>(bitmap.width * 4));
    }
    return img;
  }
  if (bitmap.codec == "rgb888") {
    QImage img(bitmap.width, bitmap.height, QImage::Format_RGB888);
    if (img.isNull()) {
      return {};
    }
    size_t const need =
        static_cast<size_t>(bitmap.width) * static_cast<size_t>(bitmap.height) * 3u;
    if (bitmap.bytes.size() < need) {
      return {};
    }
    for (int y = 0; y < bitmap.height; ++y) {
      uchar* dst = img.scanLine(y);
      auto const* src =
          bitmap.bytes.data() + static_cast<size_t>(y * bitmap.width * 3);
      std::memcpy(dst, src, static_cast<size_t>(bitmap.width * 3));
    }
    return img;
  }
  QByteArray ba(reinterpret_cast<char const*>(bitmap.bytes.data()),
                static_cast<int>(bitmap.bytes.size()));
  return QImage::fromData(ba);
}

QRectF aligned_tile_rect(QTransform const& device, QRectF const& dst)
{
  if (device.type() > QTransform::TxScale || !device.isInvertible()) {
    return dst;
  }

  // At 1:1 Qt can round negative and positive half-pixel image origins
  // apart. Round both endpoints with the same tie direction across zero.
  auto align = [](double value, double scale, double offset) {
    return (std::floor(value * scale + offset + 0.5) - offset) / scale;
  };
  return QRectF(QPointF(align(dst.left(), device.m11(), device.dx()),
                        align(dst.top(), device.m22(), device.dy())),
                QPointF(align(dst.right(), device.m11(), device.dx()),
                        align(dst.bottom(), device.m22(), device.dy())));
}

bool paint_draw_plan(QPainter* painter, PaintDrawPlanArgs const& args)
{
  if (!painter || !args.plan) {
    return false;
  }
  painter->save();
  painter->setRenderHint(QPainter::SmoothPixmapTransform, args.smooth);

  const auto device = painter->deviceTransform();
  painter->setRenderHint(QPainter::Antialiasing, false);
  bool drew_tile = false;
  for (DrawCommand const& cmd : args.plan->commands) {
    if (cmd.dst_content.empty()) {
      continue;
    }
    QRectF const bounds(cmd.dst_content.x, cmd.dst_content.y, cmd.dst_content.w,
                        cmd.dst_content.h);

    const QRectF dst = aligned_tile_rect(device, bounds);
    if (dst.isEmpty()) {
      continue;
    }
    if (cmd.kind == DrawKind::Underlay && cmd.use_lqip && !args.lqip.isNull()) {
      painter->drawImage(dst, args.lqip);
      continue;
    }
    if (cmd.kind != DrawKind::ExactTile && cmd.kind != DrawKind::CoarserTile) {
      continue;
    }
    if (!args.resolve) {
      continue;
    }
    TileBitmap dummy;
    QImage img = args.resolve(cmd.src_key, dummy);
    if (img.isNull()) {
      continue;
    }
    // Exclusive src_uv from plan.
    QRectF const src(cmd.src_uv.x, cmd.src_uv.y, cmd.src_uv.w, cmd.src_uv.h);
    painter->drawImage(dst, img, src);
    drew_tile = true;
  }
  painter->restore();
  return drew_tile;
}

}  // namespace tilelod
