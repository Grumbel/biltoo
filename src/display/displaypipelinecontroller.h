// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef DISPLAYPIPELINECONTROLLER_H
#define DISPLAYPIPELINECONTROLLER_H

#include "session/sessionloadgate.h"
#include "display/displaysurface.h"
#include "display/displaypipelinehost.h"
#include "tilelod/tile_lod_item_bag.hpp"
#include "session/sessionappearance.h"
#include "display/pathrasterservice.h"
#include "host/thumtoocache.h"

#include <QTimer>
#include <QString>
#include <QImage>
#include <QRectF>
#include <QSize>
#include <QSet>

#include <memory>
#include <unordered_map>

class ImageItem;
class QPainter;
class TileLoadCoordinator;

/**
 * Display / load pipeline collaborator for ImageView (Phase 6 Tier 5a).
 *
 * Owns load generation gate, display surfaces, focus surface id, tile LOD
 * timers, PreferCache climbs, sample install, and surface drive/bind (Tier 5b).
 * Implementation split: displaypipelinecontroller.cpp (climbs/surface/install),
 * _load.cpp (schedule/LoadAdd/gallery), _item.cpp (create/seed/want/frame).
 * SIZE.md soft-vs-logical rules stay with ImageSizeBook.
 *
 * Dual ImageView: bound to DisplayPipelineHost only (no ImageView*).
 * Async lifetime via hostObject(); Stage 2b drops concrete view().
 */
class DisplayPipelineController
{
public:

    explicit DisplayPipelineController(DisplayPipelineHost *host);
    ~DisplayPipelineController();

    /**
     * Surface that currently owns live items / viewport for install + tile ticks.
     * Dual ImageView (Stage 2c): switch which host receives PreferCache installs
     * and coordinator viewport queries. Does not reparent QTimers (those stay on
     * the hostObject() used when the timer was created).
     */
    DisplayPipelineHost *host() const { return m_host; }
    /**
     * Set the active DisplayPipelineHost (GUI thread). @p host must be non-null
     * and remain alive for the rest of the pipeline's use of it.
     */
    void setActiveHost(DisplayPipelineHost *host);

    SessionLoadGate &loadGate() { return m_loadGate; }
    const SessionLoadGate &loadGate() const { return m_loadGate; }

    DisplaySurfaceController &displaySurfaces() { return m_displaySurfaces; }
    const DisplaySurfaceController &displaySurfaces() const { return m_displaySurfaces; }

    DisplaySurface::SurfaceId &imageFocusSurfaceRef() { return m_imageFocusSurface; }

    std::unique_ptr<TileLoadCoordinator> &tileCoordinator() { return m_tileCoordinator; }
    const std::unique_ptr<TileLoadCoordinator> &tileCoordinator() const { return m_tileCoordinator; }

    /** Path→raster climb scheduler (parented to hostObject). */
    PathRasterService *pathRaster() const { return m_pathRaster; }

    QTimer *&tileLodTimer() { return m_tileLodTimer; }
    QTimer *tileLodTimer() const { return m_tileLodTimer; }

    QTimer *&tileLodZoomDebounce() { return m_tileLodZoomDebounce; }
    QTimer *tileLodZoomDebounce() const { return m_tileLodZoomDebounce; }

    /**
     * PreferCache / PathRaster quality climb for selected (or bounded) Workspace
     * items. Body moved from ImageView (Tier 5b); ImageView thin-forwards.
     */
    void ensureWorkspaceQualityClimb();
    void requestEscalateClimb(const QString &path, int wantEdge);
    int cappedDisplayEdgeForPath(const QString &path, int wantEdge) const;
    bool sampleCoversNativeLogical(const QString &path, const QImage &image) const;
    void onLadderReady(const QString &path, int maxEdge, const QImage &image);
    void maybeClimbImageModePixelsForView();
    void driveImageFocusSurface();
    void registerItemDisplaySurface(ImageItem *item);
    void unregisterItemDisplaySurface(ImageItem *item);
    void installDisplayPixels(ImageItem *item, const QImage &pixels,
                              SessionAppearance::PixelKind kind,
                              SessionImageId sid);
    /**
     * Attach an already-materialized display sample (soft or full-ready).
     * Sole pipeline owner for setPreviewImage / setSourceImageReady + layout
     * sync. Sole attach entry for already-materialized samples.
     * @see docs/IMAGEVIEW_ITEM_OWNERSHIP.md
     */
    void attachDisplaySample(ImageItem *item, const QImage &display,
                             const WorkspaceItemState &want,
                             SessionAppearance::PixelKind kind);

    /**
     * Propagate pixel / flip / orientation session edits to matching live and
     * stashed peers (same SessionImageId). Placement (pos, scale, free tilt)
     * is preserved on each peer.
     */
    void syncSessionEditPeers(ImageItem *item);
    /**
     * Intrinsic = ContentXform::layoutSize(file-native, want) — never sample dims.
     * Sole layout writer after pixel install (attachDisplaySample calls this).
     * Crop/bake and attach paths call this for file-native × want layout.
     */
    void applyContentLayoutSize(ImageItem *item, const WorkspaceItemState &wantIn);
    /**
     * Rematerialize display from ImageCache / item host for @p want.
     * Soft stand-in + async full when multi-MP. Workspace/crop/color paths
     * call this owner directly.
     */
    void rematerializeItemContent(ImageItem *item, const WorkspaceItemState &want);

    /**
     * Resolve durable/path appearance for @p item into @p fallback; apply via
     * full-raster install or rematerialize. ImageView thin-forwards.
     */
    const WorkspaceItemState *resolveStoredAppearance(ImageItem *item,
                                                      WorkspaceItemState *fallback,
                                                      SessionImageId *sidOut);
    void applyStoredAppearance(ImageItem *item);
    /**
     * Gallery restore: rematerialize from ItemWorld durable appearance when
     * applied fingerprint is stale or pixels missing. ImageView forwards.
     */
    void rematerializeGalleryItemFromStore(ImageItem *item);
    /**
     * Interactive color-grade drag: SoftPreview materialize from host ≤ GUI edge.
     * Returns false if no host or materialize failed (caller may live-grade only).
     */
    bool installInteractiveSoftPreview(ImageItem *item, const WorkspaceItemState &want);
    /**
     * After Reset Content Appearance: Gallery soft from ImageCache (or schedule
     * decode window), Image/Workspace full when cached else PathRaster climb.
     * GUI-safe: never ImageLoader::loadThumbnail / load on this path.
     */
    void reinstallModePixelsAfterIdentityReset(ImageItem *item, SessionImageId sid);
    /**
     * Drop applied ContentXform fingerprint when it no longer matches ItemWorld
     * durable appearance (mode-stash / off-canvas edits).
     */
    void clearStaleAppliedFingerprintIfNeeded(ImageItem *item);
    /**
     * Durable ±90° content bake: want composition, rematerialize, ItemWorld, undo.
     * Called from rotateContentByQuarterTurns and content chrome.
     */
    void bakeItemRotate90(ImageItem *item, int quarterTurns);
    /**
     * Durable content flip bake (chrome / toolbar).
     */
    void bakeItemFlip(ImageItem *item, bool horizontal, bool vertical);
    /**
     * Host ≤ GUI edge: materialize + attach. False if multi-MP or no host.
     * Used by content bake (rotate/flip) for the pure GUI path.
     */
    bool tryRematerializeFromHost(ImageItem *item, const WorkspaceItemState &want);
    /**
     * Async full-host materialize when multi-MP exceeds GUI edge.
     * Multi-MP full bake from ImageCache host.
     */
    void scheduleAsyncHostRematerialize(const QString &path, SessionImageId sid,
                                        const WorkspaceItemState &want);
    /** GUI-thread completion for scheduleAsyncHostRematerialize workers. */
    void finishAsyncHostRematerialize(const QString &path, SessionImageId sid,
                                      const WorkspaceItemState &want,
                                      const QImage &display);
    /** Pixel host for ImageView (no longer a friend of ImageItem). */
    void hostClearDecodedPixels(ImageItem *item);
    /** Includes Gallery LQIP guard — sole intrinsic writer path. */
    void hostSetIntrinsicSize(ImageItem *item, const QSize &size);
    void hostSetPreviewImage(ImageItem *item, const QImage &preview);
    /**
     * Gallery underlay from ImageCache only (SizeReply EMB/LQIP).
     * Scales to EMB band, installDisplayPixels + setItemPreviewImage fallback.
     * @return true if the item shows display pixels afterward.
     */
    bool tryInstallGalleryUnderlay(ImageItem *item);
    void installImageModeReplaceItem(const QString &path, const QImage &image);
    void completeLoadReplace(const QString &path, const QImage &image, quint64 generation);
    /** @p role is ImageView::LoadRole as int (avoid circular header). */
    void scheduleImageLoad(const QString &path, int role);
    /** Cancel in-flight decodes and drop session-scoped caches (Open/History). */
    void invalidateSessionLoads();
    void galleryDecodeResetPath(const QString &path);
    void galleryDecodeResetAll();
    /** @return true if probe/LQIP/pyramid work was started (not a no-op). */
    bool scheduleGalleryDecode(const QString &path);

    void scheduleTileLodAfterInteraction(int delayMs = 50);
    void purgeTilePathRam(const QString &path);
    /** Drop one item's tile session if a bag exists (shared path cache kept). No ensure. */
    void dropItemTileLodSession(ImageItem *item);
    /** Ensure pipeline-owned bag for @p item; attaches to the item. */
    tilelod::ItemBag &ensureTileBag(ImageItem *item);
    /** Detach and destroy pipeline-owned bag (canvas destroy). */
    void releaseTileBag(ImageItem *item);
    /** Detach all items and clear the map (view teardown). */
    void releaseAllTileBags();
    /** Non-owning access (nullptr if never ensured). */
    tilelod::ItemBag *tileLodBag(ImageItem *item);
    const tilelod::ItemBag *tileLodBag(const ImageItem *item) const;
    /** Crop-draft freeze: suppress tile requests/paint for this item. */
    void setItemTileLodSuppressed(ImageItem *item, bool on);
    /**
     * Per-item tile service entry (prepare + pump + issue).
     * Only TileLoadCoordinator should pass budget > 0.
     */
    void tickItemTileLod(ImageItem *item, int budget = 8);
    void dropAllTileLodSessions();
    void tickPrimaryTileLod(int budget = 8);
    void onImagePreviewLoaded(const QString &path, const QImage &image, quint64 generation,
                              int role);
    void completeLoadRestore(const QString &path, const QImage &image);
    ImageItem *createItemFromImage(const QString &path, const QImage &image,
                                   bool applyStoredSessionCrop = true);
    void seedSessionAppearancesFromPaths(const QStringList &paths,
                                         const QVector<SessionImageId> &ids);
    void seedSessionAppearanceFromState(SessionImageId sid, const QString &path);
    WorkspaceItemState wantAppearanceForItem(const ImageItem *item,
                                             SessionImageId sid) const;
    ImageItem *createPlaceholderItem(const QString &path, const QSize &intrinsicSize);
    int galleryDisplayEdgeForItem(const ImageItem *item, bool allowHighRes = false) const;
    void bindImageModeSessionCursor(ImageItem *item);
    QImage fullRasterForEdit(const QString &path) const;
    int imageModeOnScreenNeedEdge() const;
    /** User-visible climb activity label for Image-mode status (empty when idle). */
    QString imageModeClimbActivityLabel(const ImageItem *item) const;
    /** On-screen quality tier label for status bar (Gallery need/have when applicable). */
    QString pixelQualityLabel(const ImageItem *item) const;
    /**
     * Blocking native/export-quality display for one item (load + materialize
     * off GUI). Falls back to item->displayImage() when load fails.
     * ImageView::blockingExportDisplayForItem is a thin router.
     */
    QImage blockingExportDisplayForItem(const ImageItem *item) const;
    /**
     * Apply a probed file-native size to all live tiles for @p path (layout
     * size via content orient, gallery cell fixup, Image framing, pack, slideshow
     * atlas). ImageView::applyProbedImageSize is a thin router.
     */
    void applyProbedImageSize(const QString &path, const QSize &size);
    /**
     * High-res materialize of live tiles into @p targetRect (z-ordered).
     * ImageView::paintHighResExportItems is a thin router.
     */
    void paintHighResExportItems(QPainter *painter, const QRectF &sourceScene,
                                 const QRectF &targetRect) const;
    /** Scene bounds of live image tiles (no chrome), with a small margin. */
    QRectF contentExportBounds() const;
    void onImageLoaded(const QString &path, const QImage &image, quint64 generation, int role);
    bool loadImage(const QString &path);


private:
    // Load / climb / surface / install helpers (no external callers)
    /**
     * When tiles own display for @p path: tick primary tile LOD and return true
     * (PreferCache whole-frame climb should skip).
     *
     * @p countDurable when true (default): tileLodWanted **or** known durable
     * pyramid — including durable-only with no live underlay (prefetch).
     * When false: only live items with tileLodWanted (ladderReady soft
     * deliveries — avoid ticking every PreferCache underlay).
     */
    bool tickTilesIfOwnDisplay(const QString &path, bool countDurable = true);
    /**
     * Image underlay soft sources (host-raw only). @p displayReadyOut set true
     * only for rare attach-ready samples; normally false (materialize path).
     */
    QImage resolveImageModePendingPixels(const QString &path,
                                         const QImage &preview = QImage(),
                                         bool *displayReadyOut = nullptr) const;
    void scheduleImageModeNativeDecodeOnce(const QString &path);
    void ensureImageModeQualityClimb(const QString &path, const QImage &sample);
    void installImageModeSampleInPlace(ImageItem *item, const QString &path,
                                       const QImage &image,
                                       SessionAppearance::PixelKind kind);
    bool tryInstallImageModeSample(const QString &path, const QImage &image);
    bool tryInstallImageModeSampleBaked(const QString &path, const QImage &image,
                                        SessionAppearance::PixelKind kind);
    void upgradeImageModeFromLadder(const QString &path, int maxEdge, const QImage &image);
    void applyGalleryLadderReady(const QString &path, int maxEdge, const QImage &image);
    void applyWorkspaceLadderReady(const QString &path, int maxEdge, const QImage &image);
    DisplaySurface::State displaySurfaceStateForItem(const ImageItem *item,
                                                     int hostLongEdge = -1,
                                                     bool climbPending = false) const;
    bool applyDisplaySurfaceAction(ImageItem *item,
                                   const DisplaySurface::Action &act,
                                   const QImage &hostSample,
                                   int fallbackNeedEdge,
                                   PathRasterService::ClimbPolicy climbPolicy);
    void syncItemDisplaySurface(ImageItem *item, int hostLongEdge = -1,
                                bool climbPending = false);
    bool canAcceptDisplaySample(const ImageItem *item, const QImage &pixels,
                                SessionAppearance::PixelKind kind) const;
    void installImageModePendingTile(const QString &path, const QImage &preview = QImage());
    void finishLoadAddStatus(bool refreshGalleryWindow);
    bool acceptPendingLoadAdd(const QString &path, quint64 generation);
    void handleLoadAddDecodeFailure(const QString &path);
    void fillStashedItemsForPath(const QString &path, const QImage &image);
    void reassertPendingBindPlacement(const QString &path);
    void claimUnboundItemsForPendingBinds(const QString &path, const QImage &image);
    int fillLiveItemsWithDecodedPixels(const QString &path, const QImage &image,
                                       bool *sizeChangedOut);
    void createMissingLoadAddItems(const QString &path, const QImage &image,
                                   int have, int wanted);
    void applyLoadAddLayoutAfterMembership(bool sizeChanged);
    void completeLoadAdd(const QString &path, const QImage &image, quint64 generation);
    bool tryDeliverReplaceFromSlideshowRaster(const QString &path, quint64 gen);
    void scheduleSlideshowReplaceDecode(const QString &path, quint64 gen, int role);
    void scheduleClassicImageDecode(const QString &path, quint64 gen, int role);
    int galleryHaveEdgeFromItems(const QString &path, bool *anyFullOut) const;
    bool takePendingRestoreState(const QString &path, WorkspaceItemState *out);
    WorkspaceItemState appearanceForNewImageModeItem(const QString &path);
    void markAppearanceSeedAttempted(SessionImageId sid);
    void applyStoredContentAppearanceSeed(SessionImageId sid, const QString &path,
                                          const ThumtooCache::StoredContentAppearance &stored);
    int itemOnScreenNeedEdge(const ImageItem *item, bool allowHighRes = false) const;
    void resetImageModeItemPlacement(ImageItem *item);
    SessionAppearance::PixelKind pixelKindForImageModeSample(const QString &path,
                                                             const QImage &image) const;
    void frameImageModeReplaceItem(ImageItem *item, const QString &path);
    void seedEmptyWorkspaceFromReplace(const QString &path, const QImage &image);
    ImageItem *imageModeItemForPath(const QString &path) const;
    /** classicPath or any live Image-mode underlay path (spread members). */
    bool isImageModeInstallPath(const QString &path) const;
    void ensureImageFocusSurface();
    void syncImageFocusSurfaceState();

    /**
     * SessionImageId for materialize / layout: @p preferred if set, else
     * item->sessionId(), else Image-mode cursor id. Matches
     * ImageView::resolveContentEditSessionId (2215 / 2219).
     */
    SessionImageId resolveItemSessionId(
        const ImageItem *item,
        SessionImageId preferred = kInvalidSessionImageId) const;

    DisplayPipelineHost *m_host = nullptr; // not owned
    SessionLoadGate m_loadGate;
    DisplaySurfaceController m_displaySurfaces;
    DisplaySurface::SurfaceId m_imageFocusSurface = DisplaySurface::kInvalidSurfaceId;
    std::unique_ptr<TileLoadCoordinator> m_tileCoordinator;
    PathRasterService *m_pathRaster = nullptr;
    QSet<QString> m_originalDecodePending;
    QSet<QString> m_originalDecodeFailed;
    /** Stage 2: per-item tile LOD bags (owned here when attached). */
    std::unordered_map<ImageItem *, std::unique_ptr<tilelod::ItemBag>> m_tileBags;
    QTimer *m_tileLodTimer = nullptr;
    QTimer *m_tileLodZoomDebounce = nullptr;
};

#endif // DISPLAYPIPELINECONTROLLER_H
