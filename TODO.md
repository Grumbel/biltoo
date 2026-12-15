# TODO / agent handoff

Text to speech uses the OCR layer just installed on the current path. A
refresh before OCR no longer leaves an empty native copy in the member cache
that Speak treats as the whole document (`textlayercontroller.cpp`,
`hasLiveLayer` / `publishSessionLayer`).

Tile painters now align axis-aligned destinations to physical pixels.
The tile_painter CTest checks coverage at fractional offsets and zooms.

Image-mode original quality: ordinary images up to 64 Mi pixels now have an
asynchronous original-decode handoff; tiles remain visible until it completes.
Large images and page/PDF-image references still use lossy tiles. A bounded
lossless native-tile source is needed to provide original quality for those
without full-frame memory costs. Verify the handoff interactively, including
zoom, navigation, and content appearance changes.

## Status (2026-10-09)

**Tip:** fix Image mode blank after leaving slideshow (navHot settle timer).

### Fix: ImageView blank / next-prev dead after slideshow
Root cause: `m_slideshowNavLoadTimer` was created with *whichever* connect
ran first (slideshow path vs normal Image path). After a slideshow session the
slideshow-only timeout kept firing, saw `!isSlideshowSession()`, and returned
**without clearing `navHot`**. Subsequent ←/→ stayed soft-only forever; empty
soft/LQIP left a blank viewport. Gallery→Image still worked because
`Image::enter` loads without navHot.

Changes:
- Unified `ensureSlideshowNavLoadTimer()` — one callback branches on
  `isSlideshowSession()` and always clears navHot on settle.
- `stopSlideshow` stops the settle timer.
- `setSlideshowUnderlayVisible` restores *all* ImageItems (symmetric with
  `hideSlideshowUnderlay`).

### Session 2026-10-08 (tile corruption, --no-cache, thumtoo subtree)
Details and open checks: [docs/SESSION_2026-10-08_TILE_CORRUPTION.md](docs/SESSION_2026-10-08_TILE_CORRUPTION.md).
Open: GUI re-check of PDF/EPUB cover tiles; test whether the scalable-image
sub-area problem reproduces in plain MuPDF (upstream report?); `subtree push`
of thumtoo fixes; `nix build` after the subtree move; verify `--no-cache`
writes nothing.

### Source records, page profiles, Status panel
Normative: [docs/SOURCE_RECORDS.md](docs/SOURCE_RECORDS.md). PDF pages get a
thumtoo page profile (vector / raster / mixed, image dpi); the zoom floor
comes from it (`decide_zoom_floor`) instead of stepping down after
Unavailable answers (ProcessMemos denser floor removed). Every heuristic is
recorded as a decision with its reason. Panels → Status shows page analysis,
decisions, tile state and thumtoo decode counts; `BILTOO_STATUS_REPORT=<file>`
dumps it. Denser targets demand the same T+1/T+2 overview as rasters.

Open follow-ups:
- Manual GUI QA: zoom into the benchtoo `pdf-classes` (scan stops at its
  cap, vector/mixed pages to −4, Status panel values); real-world PDFs.
- EPUB: profile + stats in Status, PDF zoom rules. DjVu: profile +
  page-decode stats; zoom floor 0 (native pixels).
- Manual QA: enter/leave slideshow, then Image next/prev (this tip).

### Tile loading state machine
Normative: [docs/TILE_STATE_MACHINE.md](docs/TILE_STATE_MACHINE.md) (includes
the full audit of the old design, B1–B15 / T1–T7). Per-path `TileLoader`
owns cell states and the only request per key; `TileSession` per view
publishes demand (lease) and reports `Phase` + reason; `TileScheduler` is the
sole, event-driven issuer. Failures show on the item ("Showing lower
resolution: …" / "Tiles failed: …"). Tiles wait for the authoritative native
size (`cachedSize`).

Open follow-ups:
- Manual QA of the TILE_LOD_RUNTIME checklist in the real GUI (zoom/pan,
  Workspace duplicates, slideshow, filmstrip, PDF denser on scans).
- `flake.lock` still pins an older thumtoo; bump after thumtoo master with
  the PDF rendering rewrite is pushed (`nix build` needs it).

### Depends on
thumtoo `91995ad` (PDF + DjVu + EPUB rendering rewrites: pdf/djvu_page_profile,
*_document_render_stats, PdfCellRender / DjvuCellRender) or later.

### Bundle policy
Work-line base: `a889409`. Full stack `a889409..HEAD`.
