// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef IMAGEITEM_H
#define IMAGEITEM_H

#include <memory>
#include "imageview_types.h"
#include "color/coloradjust.h"
#include "content/contentxform.h"
#include "item/iteminteractsession.h"
#include "item/itemhandle.h"
#include "item/itemcomponents.h"
#include <QGraphicsPixmapItem>
#include <QColor>
#include <QImage>
#include <QCache>
#include <QHash>
#include <QString>
#include <QPolygonF>
#include <QRect>
#include <cstdint>

#include "tilelod/core.hpp"
#include <thumtoo/lod/tile_types.hpp>
#include "tilelod/tile_lod_item_bag.hpp"

/**
 * Render / hit-test proxy for one session image on the canvas.
 *
 * Owns display pixels, applied ContentXform fingerprint, and live placement
 * (pose). Durable content lives in ItemWorld sparse tables —
 * ImageView::sessionAppearanceValue is the store-read path. All mutators are
 * private for pixels (friend: DisplayPipelineController only). Canvas host
 * surface (pose, session, mode chrome) is public. Crop/Gallery use host
 * surface or ImageView/pipeline hosts — not ImageItem friends.
 *
 * Ownership graph (who may create, install pixels, own tile bags):
 *   docs/IMAGEVIEW_ITEM_OWNERSHIP.md
 * Mode stashes (Workspace/Gallery/Image underlay):
 *   docs/MODE_OWNERSHIP.md
 *
 * Geometry (pixmap + item transform) is independent of interaction chrome.
 * Scale/rotation/flip live in QGraphicsItem::transform; chrome is painted in
 * device/viewport pixels so anisotropic scale never stretches the controls.
 * Hit-testing compares view-pixel distances to the same logical handle centres.
 */
namespace GalleryLayout {
void setItemGalleryCellSize(class ImageItem *item, const QSizeF &sceneSize);
void applyItemPlacement(class ImageItem *item, const ItemComponents::Placement &pl);
}

class ImageItem : public QGraphicsPixmapItem
{
public:
    enum { Type = UserType + 1 };
    int type() const override { return Type; }

    /** Workspace chrome handle; type lives in itemhandle.h (Stage 2 share). */
    using Handle = ItemHandle;

    explicit ImageItem(const QString &path, const QImage &image,
                       QGraphicsItem *parent = nullptr);
    /** Placeholder tile (Gallery virtualization) — geometry from @p intrinsicSize. */
    explicit ImageItem(const QString &path, const QSize &intrinsicSize,
                       QGraphicsItem *parent = nullptr);
    ~ImageItem() override;

    QString path() const { return m_path; }
    /**
     * Stable session-image id (0 = unbound). Survives session insert/delete;
     * list index does not. Identity for appearance and Workspace association.
     */
    SessionImageId sessionId() const { return m_sessionId; }
    /**
     * @deprecated List-order cache only — shifts on insert/delete.
     * Prefer sessionId() for identity; ImageView::sessionListIndex() for list
     * position (resolves via SessionDocument when bound). After setSessionId,
     * call ImageView::refreshSessionIndexCache so the mirror cannot lag.
     */
    int sessionIndex() const { return m_sessionIndex; }
    /** DisplaySurfaceController id (0 = unbound). Host install policy key. */
    qint64 displaySurfaceId() const { return m_displaySurfaceId; }
    QSize imageSize() const;
    /** Full-resolution source sample when decoded (may be null). */
    const QImage &sourceImage() const { return m_source; }
    /**
     * Active display sample: full source when decoded, else soft preview.
     * May be null. Does not transfer ownership.
     */
    const QImage &displayImage() const
    {
        return hasDecodedPixels() ? m_source : m_preview;
    }
    const QImage &previewImage() const { return m_preview; }
    /**
     * True when a full (non-preview) decode is present. Soft preview pixels do
     * not count — gallery still schedules a higher ladder / full load.
     */
    bool hasDecodedPixels() const { return !m_source.isNull() && !m_previewPixels; }
    bool hasOriginalDisplayPixels() const { return m_originalDisplayPixels && hasDecodedPixels(); }
    void setOriginalDisplayPixels(bool original) { m_originalDisplayPixels = original; update(); }
    /** Any displayable pixels (full decode or soft preview). */
    bool hasDisplayPixels() const { return !m_source.isNull() || !m_preview.isNull(); }
    /** Long edge of current display pixels (0 if none). */
    int displayPixelLongEdge() const;
    /**
     * True when @a incomingLongEdge is strictly sharper than what we show
     * (or we have no pixels). Soft ladder upgrades use this.
     */
    bool shouldUpgradeDisplayTo(int incomingLongEdge) const;
    /**
     * Live Workspace pose as Placement (Stage 2 sole reader for item pose:
     * scale, shear, rotation, flips, opacity, z). Content 90° turns are baked
     * into pixels — not stored here.
     */
    ItemComponents::Placement placement() const;
    /** Item-local pixmap/content rect (no chrome pad). */
    QRectF contentRect() const;
    /**
     * Local rect of painted content — same as contentRect() (logical geometry).
     * Soft samples fill the layout box; selection frames use this.
     */
    QRectF displayContentRect() const;
    /** Scene AABB of the pixmap only (no chrome pad). */
    QRectF contentSceneRect() const;
    /** Content quad in scene coordinates (respects item scale/rotation). */
    QPolygonF contentScenePolygon() const;
    /**
     * Live grade mirror. Host: itemLiveColor. Paint on a view: liveColorForPaint.
     * Mutators are ImageView-only (syncLiveColorFromState).
     */
    ColorAdjustments colorAdjustments() const { return m_colorAdjust; }

    /**
     * True when an applied ContentXform fingerprint is installed (even identity).
     * Distinct from tileContentXform() fields: host-raw samples have no applied
     * fingerprint and may take live colour grade without rematerialize.
     * Host/controller logic should prefer ImageView::itemHasAppliedContentXform
     * (ItemWorld when bound); this mirror is for paint and unbound tiles.
     */
    bool hasAppliedContentXform() const { return m_hasAppliedContentXform; }

    /**
     * Applied ContentXform mirror (empty when identity-cleared).
     * Host logic: ImageView::itemAppliedContentXform. Paint/tile LOD on a view:
     * liveContentXformForPaint(). Install mutators are ImageView-only (private).
     */
    ContentXform::Value tileContentXform() const;

    /** When false, the item cannot be selected or dragged (classic viewer). */
    bool isInteractive() const { return m_interactive; }

    /**
     * Gallery Grid-Crop: visible area is a centred cell of this size in *scene*
     * units (after item scale). Empty size clears cropping.
     */
    QSizeF galleryCellSize() const { return m_galleryCellSize; }

    /** Map a scene position to integer pixel coordinates, or (-1,-1) if outside. */
    QPoint pixelAtScenePos(const QPointF &scenePos) const;
    QColor colorAtPixel(const QPoint &pixel) const;

    /** Which handle (if any) is under the given item-local position. */
    Handle handleAt(const QPointF &itemPos) const;

    /** True when a scale/rotate/chrome handle is under item-local @p itemPos. */
    bool hasHandleAt(const QPointF &itemPos) const;

    /**
     * View-driven handle interaction (bypasses QGraphicsItem shape delivery).
     * Used so rotated / anisotropically scaled chrome stays hittable even when
     * shape() alone would miss the device-space controls.
     */
    /**
     * Start continuous handle drag. Writes press scratch to @p outPress when
     * true if any handle hit. Continuous drag when outPress->hasContinuousHandle();
     * chrome (flip/90°) activates immediately and has no continuous handle.
     * One-shot chrome buttons (flip/raise/…) return true without arming drag.
     */
    bool beginHandleInteraction(const QPointF &scenePos, Qt::KeyboardModifiers mods,
                                HandlePressScratch *outPress = nullptr);
    void updateHandleInteraction(const QPointF &scenePos, Qt::KeyboardModifiers mods,
                                 HandlePressScratch &press);
    /**
     * Finish continuous handle drag. @p continuous is the press-time handle
     * (HandlePressScratch::handle); geometry commit skipped for None / OpacitySlider.
     */
    void endHandleInteraction(Handle continuous = Handle::None);

    /** Paint transform chrome in device pixels (identity world transform). */
    void paintInteractionChrome(QPainter *painter) const;
    /** Selection outline only (multi-select); no scale/rotate/chrome buttons. */
    void paintSelectionFrame(QPainter *painter) const;
    /** View-driven hover highlight for chrome (keeps highlight in sync with hits). */
    Handle hoverHandle() const { return m_hoverHandle; }
    QRectF boundingRect() const override;
    QPainterPath shape() const override;

    /** True when on-screen need exceeds soft max (tiles should own display). */
    bool tileLodWanted() const;
    /** Live TileLodController when pipeline bag is attached; else nullptr. */
    tilelod::TileLodController *tileLodController() const;

    // --- Canvas host surface (ImageView / mode controllers; not pixel authority) ---
    void setSessionId(SessionImageId id) { m_sessionId = id; }
    void setSessionIndex(int index) { m_sessionIndex = index; }
    void setInteractive(bool on);
    void setGallerySelectable(bool on);
    void invalidateDeviceCache();
    void setScaleHandlesEnabled(bool on);
    void setHoverHandle(Handle h);
    void setGalleryCellSize(const QSizeF &sceneSize);
    void applyPlacement(const ItemComponents::Placement &pl);
    static void setContentEditMarksVisible(bool on);
    static bool contentEditMarksVisible();
    void setDisplaySurfaceId(qint64 id) { m_displaySurfaceId = id; }
    void setColorAdjustments(const ColorAdjustments &adj);
    void setColorAdjustmentsRecord(const ColorAdjustments &adj);
    ContentXform::Value liveContentXformForPaint() const;
    ColorAdjustments liveColorForPaint() const;
    void setAppliedContentXform(const ContentXform::Value &x)
    {
        m_appliedContentXform = x;
        m_hasAppliedContentXform = true;
        clearTileGradedCache();
    }
    void clearAppliedContentXform()
    {
        m_appliedContentXform = {};
        m_hasAppliedContentXform = false;
        clearTileGradedCache();
    }


    /** True when pipeline bag is suppressed (crop draft, etc.). */
    bool tileLodSuppressed() const
    {
        return m_tileLodAttached && m_tileLodAttached->suppressed;
    }
    /** True when at least one grid tile has arrived. */
    bool tileLodActive() const;
    /** Succeeded tiles in global path RAM (registry), even without a controller. */
    bool tileLodHasPathRam() const;
    /** All exact visible tiles present and scale hold settled. */
    bool tileLodViewportCovered() const;
    /** Visible tile keys Succeeded or Failed — stop zero-tile re-issue. */
    bool tileLodSettled() const;
    /** One-line BILTOO_TILE_DEBUG sample (empty if no session). */
    QString tileLodDebugLine() const;

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;
    void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override;
    void hoverMoveEvent(QGraphicsSceneHoverEvent *event) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override;

private:
    void applyLocalTransform();
    void updateDisplayedPixmap();
    void refreshStackingOrder();
    void notifyViewStatus();
    /**
     * Gallery scroll path: bake display sample into QPixmap and enable
     * ItemCoordinateCache so OpenGL+scroll does not re-stretch soft every frame.
     * No-op for interactive (Workspace) items. Tile-LOD cells stay NoCache.
     */
    void syncGalleryScrollCache();
    /** Local clip rect for gallery crop, or empty if none. */
    QRectF galleryClipLocal() const;
    /** Item-local centre of a handle (pre-transform local coordinates). */
    QPointF handleCenter(Handle h) const;
    /**
     * Max singular value of (view × item) linear transform: screen px per local unit
     * along the most stretched axis. Used for drawing chrome at ~constant screen size.
     */
    qreal screenScale() const;
    void paintInteractionChrome(QPainter *painter, const QRectF &localRect) const;
    void activateChromeHandle(Handle h);
    QRectF opacitySliderRect() const;
    void setOpacityFromSliderPos(const QPointF &scenePos);
    /** View-pixel position of an item-local point (first attached view). */
    QPointF localToViewPx(const QPointF &local) const;
    QPointF sceneToViewPx(const QPointF &scene) const;

    QString m_path;
    // Tile + pixel mutators — DisplayPipelineController only (sole friend).
    friend class DisplayPipelineController;
    void setPath(const QString &path);
    void setIntrinsicSize(const QSize &size);
    /** Display-ready full sample (no geometry re-entry). Preferred install path. */
    void setSourceImageReady(const QImage &image);
    void setPreviewImage(const QImage &preview);
    /** Clear display pixels; keeps applied ContentXform fingerprint. */
    void clearDecodedPixels();

    void tickTileLod(int budget = 8);
    /** Plan/paint helpers (ImageItem paint + tick only). */
    void prepareTileLod();
    void prepareTileLodPlan();
    /** TileLoader change → coalesced repaint (installed per controller). */
    void installTileChangeHook();
    qreal tileDevicePerContent() const;
    QSize tileNativeSize() const;
    void clearTileGradedCache() const;
    QImage resolveGradedTile(tilelod::TileKey const &key,
                             ColorAdjustments const &grade) const;
    /**
     * Single access path for tile runtime state.
     * Pipeline-owned bag only (attached by DisplayPipelineController).
     */
    tilelod::ItemBag &tileLodBag();
    const tilelod::ItemBag &tileLodBag() const;
    /** Non-owning pointer to pipeline map entry. */
    void attachTileLodBag(tilelod::ItemBag *bag);
    void detachTileLodBag();

    /**
     * Drop the item cache after the current paint returns. Never call
     * setCacheMode() from paint(): Qt's drawItemHelper still holds the cache
     * object and writes to it after paint (use-after-free, crash in
     * QPixmapCache::Key::~Key).
     */
    void deferCacheOff();
    std::shared_ptr<bool> m_selfAlive = std::make_shared<bool>(true);

    /** Non-owning when pipeline holds the unique_ptr in its map. */
    tilelod::ItemBag *m_tileLodAttached = nullptr;
    SessionImageId m_sessionId = kInvalidSessionImageId;
    int m_sessionIndex = -1; // list order cache only
    qint64 m_displaySurfaceId = 0;
    QImage m_source;
    ColorAdjustments m_colorAdjust;
    /** Valid when m_source is null (placeholder) or as size cache. */
    QSize m_intrinsicSize;
    /** Downscaled stand-in; intrinsic size stays full resolution. */
    QImage m_preview;
    bool m_previewPixels = false;
    bool m_originalDisplayPixels = false;
    qreal m_scaleX = 1.0;
    qreal m_scaleY = 1.0;
    qreal m_shear = 0.0;
    qreal m_rotation = 0.0;
    qreal m_opacity = 1.0;
    qreal m_stackZ = 0.0;
    bool m_hFlip = false;
    bool m_vFlip = false;
    static bool s_contentEditMarksVisible;
    ContentXform::Value m_appliedContentXform;
    bool m_hasAppliedContentXform = false;
    bool m_interactive = false;
    bool m_scaleHandlesEnabled = false;
    /** Scene-space crop cell for Grid-Crop gallery; empty = no crop. */
    QSizeF m_galleryCellSize;

    /** View-driven hover + continuous-drag paint hot (set at begin continuous). */
    Handle m_hoverHandle = Handle::None;
    QPointF scaleAnchorLocal(Handle h) const;
    /** Field mutators — only applyPlacement may write live pose (Stage 2). */
    void setItemScale(qreal scale);
    void setItemScale(qreal scaleX, qreal scaleY);
    void setItemShear(qreal shear);
    void setItemRotation(qreal degrees);
    void setItemOpacity(qreal opacity);
    void setItemHFlip(bool on);
    void setItemVFlip(bool on);
    void setStackZ(qreal z);

    void applyScaleHandleDrag(const QPointF &scenePos, Qt::KeyboardModifiers mods,
                               HandlePressScratch &press);
    void applyShearHandleDrag(const QPointF &scenePos, HandlePressScratch &press);
};

#endif // IMAGEITEM_H
