// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tilelod/tile_painter.hpp"

#include <cstdio>

int main()
{
  using namespace tilelod;
  DrawPlan plan;
  for (int x : {-256, 0}) {
    for (int y : {-256, 0}) {
      plan.commands.push_back({{double(x), double(y), 256, 256}, {},
                               {0, 0, 256, 256}, DrawKind::ExactTile});
    }
  }

  // Partial alpha exposes double painting as well as holes.
  QImage tile(256, 256, QImage::Format_ARGB32_Premultiplied);
  tile.fill(QColor(255, 255, 255, 128));
  PaintDrawPlanArgs args;
  args.plan = &plan;
  args.resolve = [&](auto const&, auto const&) { return tile; };

  for (double zoom : {1.0, 0.75, 1.33}) {
    for (double dpr : {1.0, 1.5}) {
      for (bool smooth : {false, true}) {
        QImage canvas(256, 256, tile.format());
        canvas.setDevicePixelRatio(dpr);
        canvas.fill(Qt::transparent);
        QPainter painter(&canvas);
        painter.setRenderHint(QPainter::Antialiasing, zoom != 1.0);
        painter.translate(151.5 / dpr, 137.5 / dpr);
        painter.scale(zoom, zoom);
        args.smooth = smooth;
        if (!paint_draw_plan(&painter, args)) {
          return 1;
        }
        painter.end();
        for (int y = 0; y < canvas.height(); ++y) {
          for (int x = 0; x < canvas.width(); ++x) {
            if (qAlpha(canvas.pixel(x, y)) != 128) {
              std::fprintf(stderr, "Coverage error at %d,%d zoom=%g DPR=%g smooth=%d\n",
                           x, y, zoom, dpr, smooth);
              return 1;
            }
          }
        }
      }
    }
  }
}
