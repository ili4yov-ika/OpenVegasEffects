#pragma once

#include <QDockWidget>

#include <QVector>
#include <QPixmap>
#include <QPointer>
#include <QHash>
#include <QSet>
#include <QPersistentModelIndex>
#include <QStringList>

#include "media/MediaManager.h"
#include "media/MediaAsset.h"

class QLabel;
class QMimeData;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QToolButton;
class QThreadPool;
class QUndoStack;

namespace openvegas {
namespace media { class WaveformCache; }
namespace ui {

// Mirrors the reference "Media" panel: lists imported media assets with
// search/filter and metadata, and supports drag-and-drop (export a file path
// onto the timeline; drop files here to import them).
class MediaPanel : public QDockWidget
{
    Q_OBJECT

public:
    // A composite shot of the project, listed beside the media as the
    // reference lists its CompositionAssets.
    struct CompositeShotEntry
    {
        QString id;
        QString name;
        QSize size;
        double frameRate = 30.0;
        double durationSeconds = 0.0;
        bool primary = false;
        bool open = false;
        // A still its row shows as its picture: a Photoshop document's path
        // for a shot imported from one (its layers are the shot's).
        QString previewPath;
    };

    explicit MediaPanel(QWidget* parent = nullptr);
    ~MediaPanel() override;

    void setMediaManager(media::MediaManager* manager);
    void setCompositeShots(const QVector<CompositeShotEntry>& shots);
    // Id of the composite shot selected in the list, empty for media.
    QString selectedCompositeShotId() const;
    // The drag a row starts: the media's path or the shot's id, for the
    // timeline to make a layer of (the asset's file as a URL too, for the
    // Trimmer and other drop targets).
    QMimeData* dragData(const QListWidgetItem* item) const;
    void setUndoStack(QUndoStack* stack);
    void setMediaLabel(const core::Identifier& id, const QColor& color);
    // The asset's pixel aspect override (MediaOverrideOptions::
    // PixelAspectRatio), one History step.
    void setMediaPixelAspect(const core::Identifier& id, bool overridden, int pixelAspect);
    // Every Media Properties setting of `edited` onto the asset, one History
    // step (named after the property when only one changed).
    void setMediaOverrides(const core::Identifier& id, const media::MediaAsset& edited);
    // Media > Properties (MediaSettingsDialog) for a video or image asset.
    void showMediaProperties(const core::Identifier& id);
    // A model's Properties: the Model3DSettingsDialog on its import settings
    // and material edits; what it changes is one step of History.
    void showModelProperties(const core::Identifier& id);
    void refresh();
    QString selectedFilePath() const;

signals:
    void mediaActivated(const QString& filePath);
    void importRequested(const QStringList& paths);
    void importCommandRequested();
    // Import > 3D Model Animation... (the reference's MediaActions entry).
    void importModelAnimationRequested();
    void mediaRemoved(const QString& filePath);
    void mediaMetadataModified();
    void relinkRequested(const QString& oldPath, const QString& newPath);
    void proxyModeRequested(const core::Identifier& assetId, media::ProxyMode mode);
    void newCompositeShotRequested();
    void compositeShotActivated(const QString& shotId);
    void compositeShotPropertiesRequested(const QString& shotId);
    void compositeShotRemoveRequested(const QString& shotId);
    void compositeShotSaveRequested(const QString& shotId);
    void primaryCompositeShotRequested(const QString& shotId, bool primary);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void rebuildList();
    void removeSelected();
    QString metadataText(const media::MediaAsset& asset) const;
    void createFolder();
    void showContextMenu(const QPoint& position);
    // The lines under a row's name in the thumbnail view, as the reference
    // writes them ("630 x 476 pixels", "00:03:12:16 @ 60fps, stereo @
    // 48000Hz").
    QStringList detailLines(const media::MediaAsset& asset) const;
    QStringList detailLines(const CompositeShotEntry& shot) const;
    // Whether a media item is a part of a Photoshop document listed as a
    // composite shot (a layer, a smart object's source): the shot stands
    // for it, so it is neither listed nor counted.
    bool partOfListedDocument(const media::MediaAsset& asset) const;
    // A still's preview, scaled to the thumbnail; cached by file and time.
    QPixmap stillPreview(const QString& path, const QString& readPath) const;
    // A video's frame, read on a worker thread; the row shows the video
    // placeholder until it arrives.
    media::WaveformCache* m_audioPeaks = nullptr;
    QPixmap audioPreview(const media::MediaAsset& asset);
    QPixmap videoPreview(const media::MediaAsset& asset, QListWidgetItem* item);
    void videoPreviewReady(const QString& key, const QImage& image, qreal ratio);

    enum class GroupMode { None, Folder, Media };
    enum class ArrangeMode { Name, Type };

    media::MediaManager* m_manager = nullptr;
    quint64 m_managerEpoch = 0;
    QPointer<QUndoStack> m_undoStack;
    QLineEdit* m_search = nullptr;
    QListWidget* m_list = nullptr;
    QToolButton* m_removeButton = nullptr;
    QLabel* m_countLabel = nullptr;
    QStringList m_virtualFolders;
    QVector<CompositeShotEntry> m_shots;
    QSet<QString> m_listedDocuments;
    QPoint m_dragStart;
    int m_dragRow = -1;
    GroupMode m_groupMode = GroupMode::Folder;
    ArrangeMode m_arrangeMode = ArrangeMode::Name;
    bool m_descending = false;
    // The thumbnail view (rows with a framed preview and detail lines, the
    // reference's) is the default; the list view is one compact line each.
    bool m_thumbnailMode = true;
    QHash<QString, QPersistentModelIndex> m_pendingPreviews;
    QThreadPool* m_previewPool = nullptr;
};

} // namespace ui
} // namespace openvegas
