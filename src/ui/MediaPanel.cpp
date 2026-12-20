#include "media/AudioWaveform.h"
#include "ui/MediaPanel.h"
#include "ui_Media.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QFileDialog>
#include <QFileInfo>
#include <QDateTime>
#include <QImageReader>
#include <QPixmapCache>
#include <QInputDialog>
#include <QMenu>
#include <QMimeData>
#include <QPixmap>
#include <QPointer>
#include <QSettings>
#include <QUndoStack>
#include <QUndoCommand>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QThreadPool>
#include "media/VideoProbe.h"
#include <cmath>
#include "media/PsdDocument.h"
#include "media/LayeredImage.h"
#include "ui/Theme.h"
#include "ui/EffectPlacement.h"
#include "ui/MediaSettingsDialog.h"
#include "ui/Model3DSettingsDialog.h"
#include <QApplication>
#include <QDrag>
#include <QMouseEvent>
#include "app/Settings.h"
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <utility>

// The Media panel (ui/panels/Media.ui): the project's composite shots and
// media, searchable, arranged by name or type and grouped by folder or kind,
// as a list or as thumbnails. It imports (buttons and file drops), starts
// drags into the timeline, and edits what belongs to a media item - its
// label color, Media Properties (aspect, rate, alpha, color, decoding,
// audio stream), a model's import settings and materials, its proxy and
// relinking - each change as one undo step.
//
// Item data: UserRole the asset's index in the media manager, +1 its path
// (the drag payload), +2 its label color.

namespace openvegas {
namespace ui {

namespace {
// Item data: a composite shot's id, on rows that list a shot.
constexpr int kShotIdRole = Qt::UserRole + 3;

// Item data for the thumbnail view: the name alone, the lines under it, the
// preview (a QPixmap) and, when there is none, the placeholder drawn instead.
constexpr int kNameRole = Qt::UserRole + 4;
constexpr int kDetailRole = Qt::UserRole + 5;
constexpr int kPreviewRole = Qt::UserRole + 6;
constexpr int kPlaceholderRole = Qt::UserRole + 7;
constexpr int kPrimaryRole = Qt::UserRole + 8;

// The framed preview of the reference's Media rows: 106 x 60 pixels, the
// placeholders (resources/icons/media) drawn at that size with their frame.
constexpr QSize kPreviewSize(106, 60);

// A row of the thumbnail view as the reference draws it: the preview on the
// left, the name and the detail lines beside it. Headings and the list view
// draw as plain rows.
class MediaRowDelegate : public QStyledItemDelegate
{
public:
    MediaRowDelegate(const bool* thumbnails, QObject* parent)
        : QStyledItemDelegate(parent), m_thumbnails(thumbnails) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        if (*m_thumbnails && index.data(kNameRole).isValid()) size.setHeight(kPreviewSize.height() + 6);
        return size;
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (!*m_thumbnails || !index.data(kNameRole).isValid()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QWidget* widget = opt.widget;
        QStyle* style = widget ? widget->style() : QApplication::style();
        // Background and selection only: the text and icon are drawn here.
        opt.text.clear();
        opt.icon = QIcon();
        style->drawPrimitive(QStyle::PE_PanelItemViewItem, &opt, painter, widget);

        painter->save();
        const QRect box(QPoint(opt.rect.left() + 4, opt.rect.top() + 3), kPreviewSize);
        const QPixmap preview = index.data(kPreviewRole).value<QPixmap>();
        if (!preview.isNull()) {
            QSize shown = preview.deviceIndependentSize().toSize().scaled(box.size(), Qt::KeepAspectRatio);
            const QRect target(box.center() - QPoint(shown.width() / 2, shown.height() / 2) + QPoint(1, 1), shown);
            painter->drawPixmap(target, preview);
        } else {
            const QString path = index.data(kPlaceholderRole).toString();
            QIcon& placeholder = m_placeholders[path];
            if (placeholder.isNull()) placeholder = QIcon(path);
            placeholder.paint(painter, box);
        }
        // The label color, as a stripe down the preview's left edge.
        const QColor label = index.data(Qt::UserRole + 2).value<QColor>();
        if (label.isValid()) painter->fillRect(QRect(box.left(), box.top(), 4, box.height()), label);

        const int textLeft = box.right() + 8;
        if (index.data(kPrimaryRole).toBool() && opt.rect.right() > textLeft + 100) {
            painter->setPen(QColor(210, 210, 210));
            painter->drawText(QRect(opt.rect.right() - 23, box.top(), 20, 20),
                              Qt::AlignCenter, QString(QChar(0x2605)));
        }
        QRect text(textLeft, box.top() + 1, opt.rect.right() - textLeft - (index.data(kPrimaryRole).toBool() ? 25 : 4), box.height());
        const bool selected = opt.state & QStyle::State_Selected;
        const QVariant foreground = index.data(Qt::ForegroundRole);
        QColor nameColour = foreground.isValid() ? foreground.value<QBrush>().color()
                          : opt.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
        QFont nameFont = opt.font;
        painter->setFont(nameFont);
        painter->setPen(nameColour);
        const QFontMetrics nameMetrics(nameFont);
        const QString name = nameMetrics.elidedText(index.data(kNameRole).toString(), Qt::ElideMiddle, text.width());
        painter->drawText(text, Qt::AlignLeft | Qt::AlignTop, name);
        QFont detailFont = opt.font;
        if (opt.font.pointSizeF() > 0) detailFont.setPointSizeF(qMax(6.0, opt.font.pointSizeF() * 0.85));
        else if (opt.font.pixelSize() > 0) detailFont.setPixelSize(qMax(8, int(opt.font.pixelSize() * 0.85)));
        painter->setFont(detailFont);
        QColor detailColour = opt.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
        detailColour.setAlphaF(0.75);
        painter->setPen(detailColour);
        const QFontMetrics detailMetrics(detailFont);
        int y = text.top() + nameMetrics.height() + 2;
        for (const QString& line : index.data(kDetailRole).toStringList()) {
            if (y + detailMetrics.height() > opt.rect.bottom()) break;
            painter->drawText(QRect(text.left(), y, text.width(), detailMetrics.height()), Qt::AlignLeft | Qt::AlignTop,
                              detailMetrics.elidedText(line, Qt::ElideRight, text.width()));
            y += detailMetrics.height();
        }
        painter->restore();
    }

private:
    const bool* m_thumbnails;
    mutable QHash<QString, QIcon> m_placeholders;
};

// A timecode as the reference writes it in Media: hours, minutes, seconds
// and frames at the media's rate.
QString formatTimecode(double seconds, double frameRate)
{
    const int rate = qMax(1, int(std::lround(frameRate > 0.0 ? frameRate : 30.0)));
    const qint64 frames = qint64(std::llround(qMax(0.0, seconds) * rate));
    const qint64 totalSeconds = frames / rate;
    return QStringLiteral("%1:%2:%3:%4")
        .arg(totalSeconds / 3600, 2, 10, QLatin1Char('0'))
        .arg((totalSeconds / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(totalSeconds % 60, 2, 10, QLatin1Char('0'))
        .arg(frames % rate, 2, 10, QLatin1Char('0'));
}

// Undo of a label color change.
class MediaLabelCommand : public QUndoCommand
{
public:
    MediaLabelCommand(std::function<void(const QColor&)> apply,
                      QColor before, QColor after, const QString& text)
        : QUndoCommand(text), m_apply(std::move(apply)),
          m_before(before), m_after(after) {}
    void undo() override { apply(m_before); }
    void redo() override { apply(m_after); }
private:
    void apply(const QColor& color) {
        m_apply(color);
    }
    std::function<void(const QColor&)> m_apply;
    QColor m_before, m_after;
};
// What Media Properties edits on an asset (MediaOverrideOptions, a
// sequence's rate, a still's alpha and aspect).
struct MediaOverrides
{
    bool aspect = false;
    int aspectKind = 0;
    bool rate = false;
    double rateValue = 0.0;
    double sequenceRate = 0.0;
    bool alpha = false;
    int alphaMode = 0;
    int levels = 0;
    int space = 0;
    bool hardware = true;
    int audioStream = -1;

    static MediaOverrides of(const media::MediaAsset& asset)
    {
        MediaOverrides o;
        o.aspect = asset.overridesPixelAspect();
        o.aspectKind = asset.pixelAspectOverride();
        o.rate = asset.overridesFrameRate();
        o.rateValue = asset.frameRateOverride();
        o.sequenceRate = asset.sequenceFrameRate();
        o.alpha = asset.overridesAlpha();
        o.alphaMode = asset.alphaOverride();
        o.levels = asset.colorLevels();
        o.space = asset.colorSpace();
        o.hardware = asset.hardwareDecoding();
        o.audioStream = asset.audioStreamIndex();
        return o;
    }
    void applyTo(media::MediaAsset& asset) const
    {
        asset.setPixelAspectOverride(aspect, aspectKind);
        asset.setFrameRateOverride(rate, rateValue);
        if (asset.isImageSequence()) asset.setSequenceFrameRate(sequenceRate);
        asset.setAlphaOverride(alpha, alphaMode);
        asset.setColorLevels(levels);
        asset.setColorSpace(space);
        asset.setHardwareDecoding(hardware);
        asset.setAudioStreamIndex(audioStream);
    }
    bool sameAspect(const MediaOverrides& o) const { return aspect == o.aspect && aspectKind == o.aspectKind; }
    bool sameRate(const MediaOverrides& o) const
    {
        return rate == o.rate && qFuzzyCompare(rateValue + 1.0, o.rateValue + 1.0)
               && qFuzzyCompare(sequenceRate + 1.0, o.sequenceRate + 1.0);
    }
    bool sameAlpha(const MediaOverrides& o) const { return alpha == o.alpha && alphaMode == o.alphaMode; }
};

// Undo of a Media Properties change.
class MediaOverridesCommand : public QUndoCommand
{
public:
    MediaOverridesCommand(std::function<void(const MediaOverrides&)> apply, MediaOverrides before,
                          MediaOverrides after, const QString& text)
        : QUndoCommand(text), m_apply(std::move(apply)), m_before(before), m_after(after) {}
    void undo() override { m_apply(m_before); }
    void redo() override { m_apply(m_after); }
private:
    std::function<void(const MediaOverrides&)> m_apply;
    MediaOverrides m_before, m_after;
};

// The kind's name, also the key "Arrange By: Type" sorts by.
QString kindText(media::MediaKind kind)
{
    switch (kind) {
    case media::MediaKind::Video:
        return QStringLiteral("Video");
    case media::MediaKind::Image:
        return QStringLiteral("Image");
    case media::MediaKind::Audio:
        return QStringLiteral("Audio");
    case media::MediaKind::Composition:
        return QStringLiteral("Composition");
    case media::MediaKind::Model3D:
        return QStringLiteral("3D Model");
    case media::MediaKind::Model3DAnimation:
        return QStringLiteral("3D Model Animation");
    }
    return QString();
}

// Formats a duration in seconds as HH:MM:SS.mmm for the metadata line.
QString formatDuration(double seconds)
{
    if (seconds < 0.0) {
        seconds = 0.0;
    }
    const int totalMs = static_cast<int>(seconds * 1000.0 + 0.5);
    const int ms = totalMs % 1000;
    const int totalSeconds = totalMs / 1000;
    const int h = totalSeconds / 3600;
    const int m = (totalSeconds % 3600) / 60;
    const int s = totalSeconds % 60;
    return QStringLiteral("%1:%2:%3.%4")
        .arg(h, 2, 10, QLatin1Char('0'))
        .arg(m, 2, 10, QLatin1Char('0'))
        .arg(s, 2, 10, QLatin1Char('0'))
        .arg(ms, 3, 10, QLatin1Char('0'));
}
} // namespace

MediaPanel::MediaPanel(QWidget* parent)
    : QDockWidget(parent)
{
    Ui::MediaPanel form;
    form.setupUi(this);
    m_search = form.media_panel_search;
    m_removeButton = form.MediaPanelTrashButton;
    m_countLabel = form.media_panel_count;
    m_list = form.listView;
    m_audioPeaks = new media::WaveformCache(this);
    connect(m_audioPeaks, &media::WaveformCache::peaksReady, this, [this](const QString& path) {
        if (!m_manager || !m_thumbnailMode) return;
        for (int i = 0; i < m_list->count(); ++i) {
            auto* item = m_list->item(i);
            if (item->data(Qt::UserRole + 1).toString() == path)
                item->setData(kPreviewRole, audioPreview(m_manager->assetByFilePath(path)));
        }
    });
    // uic sanitises '-' into '_' in both the generated member and the runtime
    // name.  Restore the reference names used by styles and automation.
    m_search->setObjectName(QStringLiteral("media-panel-search"));
    m_countLabel->setObjectName(QStringLiteral("media-panel-count"));

    connect(m_search, &QLineEdit::textChanged, this, [this](const QString&) { rebuildList(); });
    connect(form.toolButtonImport, &QToolButton::clicked,
            this, &MediaPanel::importCommandRequested);
    // Its arrow offers the reference's Import entries this port has: media,
    // and a file's 3D model animations.
    {
        auto* imports = new QMenu(form.toolButtonImport);
        imports->setObjectName(QStringLiteral("mediaImportMenu"));
        connect(imports->addAction(QCoreApplication::translate("biff::ui::media::MediaActions", "Media...")),
                &QAction::triggered, this, &MediaPanel::importCommandRequested);
        QAction* animation = imports->addAction(
            QCoreApplication::translate("biff::ui::media::MediaActions", "3D Model Animation..."));
        animation->setObjectName(QStringLiteral("mediaImportModelAnimation"));
        connect(animation, &QAction::triggered, this, &MediaPanel::importModelAnimationRequested);
        form.toolButtonImport->setMenu(imports);
        form.toolButtonImport->setPopupMode(QToolButton::MenuButtonPopup);
    }
    form.toolButtonImport->setIcon(QIcon(QStringLiteral(":/icons/open.svg")));
    form.MediaPanelNewFolderButton->setIcon(QIcon(QStringLiteral(":/icons/add.svg")));
    form.MediaPanelFolderButton->setIcon(QIcon(QStringLiteral(":/icons/open.svg")));
    form.MediaPanelCompositeShotButton->setIcon(
        QIcon(QStringLiteral(":/icons/render-timeline.svg")));
    m_removeButton->setIcon(QIcon(QStringLiteral(":/text-icons/remove.svg")));
    form.toolButtonMediaOptions->setIcon(QIcon(QStringLiteral(":/icons/list.svg")));
    form.toolButtonMediaThumbnails->setIcon(QIcon(QStringLiteral(":/icons/grid.svg")));

    connect(form.MediaPanelFolderButton, &QToolButton::clicked,
            this, &MediaPanel::createFolder);
    connect(form.MediaPanelCompositeShotButton, &QToolButton::clicked,
            this, &MediaPanel::newCompositeShotRequested);
    connect(m_removeButton, &QToolButton::clicked, this, &MediaPanel::removeSelected);
    connect(m_list, &QListWidget::itemSelectionChanged, this, [this] {
        m_removeButton->setEnabled(m_list->selectionModel()->hasSelection());
    });

    // List or thumbnail view, and the Arrange By and Group By menus. The
    // thumbnail view is the reference's rows (MediaRowDelegate); the list
    // view one compact line each.
    m_previewPool = new QThreadPool(this);
    m_previewPool->setMaxThreadCount(2);
    m_list->setItemDelegate(new MediaRowDelegate(&m_thumbnailMode, m_list));
    auto* viewModes = new QButtonGroup(this);
    m_list->setIconSize(QSize(12, 16));
    viewModes->setExclusive(true);
    viewModes->addButton(form.toolButtonMediaOptions);
    viewModes->addButton(form.toolButtonMediaThumbnails);
    connect(form.toolButtonMediaThumbnails, &QToolButton::toggled, this, [this](bool checked) {
        m_thumbnailMode = checked;
        rebuildList();
    });

    auto* sortDirection = new QToolButton(form.mediaContentWidget);
    sortDirection->setObjectName(QStringLiteral("mediaSortDirection"));
    sortDirection->setCheckable(true);
    sortDirection->setAutoRaise(true);
    sortDirection->setFixedSize(24, 24);
    sortDirection->setText(QStringLiteral("A↓"));
    sortDirection->setToolTip(tr("Reverse sort order"));
    form.mediaSortRow->addWidget(sortDirection);
    connect(sortDirection, &QToolButton::toggled, this, [this, sortDirection](bool descending) {
        m_descending = descending;
        sortDirection->setText(descending ? QStringLiteral("Z↑") : QStringLiteral("A↓"));
        rebuildList();
    });
    QMenu* arrangeMenu = new QMenu(form.mediaArrangeButton);
    QAction* byName = arrangeMenu->addAction(tr("Name"));
    QAction* byType = arrangeMenu->addAction(tr("Type"));
    form.mediaArrangeButton->setMenu(arrangeMenu);
    connect(byName, &QAction::triggered, this, [this, button = form.mediaArrangeButton] {
        m_arrangeMode = ArrangeMode::Name;
        button->setText(tr("Arrange By: Name"));
        rebuildList();
    });
    connect(byType, &QAction::triggered, this, [this, button = form.mediaArrangeButton] {
        m_arrangeMode = ArrangeMode::Type;
        button->setText(tr("Arrange By: Type"));
        rebuildList();
    });

    QMenu* groupMenu = new QMenu(form.mediaGroupButton);
    QAction* noGroup = groupMenu->addAction(tr("None"));
    QAction* folderGroup = groupMenu->addAction(tr("Folder"));
    QAction* mediaGroup = groupMenu->addAction(tr("Media"));
    form.mediaGroupButton->setMenu(groupMenu);
    connect(noGroup, &QAction::triggered, this, [this, button = form.mediaGroupButton] {
        m_groupMode = GroupMode::None;
        button->setText(tr("Group By: None"));
        rebuildList();
    });
    connect(folderGroup, &QAction::triggered, this, [this, button = form.mediaGroupButton] {
        m_groupMode = GroupMode::Folder;
        button->setText(tr("Group By: Folder"));
        rebuildList();
    });
    connect(mediaGroup, &QAction::triggered, this, [this, button = form.mediaGroupButton] {
        m_groupMode = GroupMode::Media;
        button->setText(tr("Group By: Media"));
        rebuildList();
    });

    QMenu* newMenu = new QMenu(form.MediaPanelNewFolderButton);
    QAction* newFolder = newMenu->addAction(tr("Folder"));
    QAction* newComposite = newMenu->addAction(tr("Composite Shot"));
    form.MediaPanelNewFolderButton->setMenu(newMenu);
    form.MediaPanelNewFolderButton->setPopupMode(QToolButton::InstantPopup);
    connect(newFolder, &QAction::triggered, this, &MediaPanel::createFolder);
    connect(newComposite, &QAction::triggered, this, &MediaPanel::newCompositeShotRequested);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QListWidget::customContextMenuRequested,
            this, &MediaPanel::showContextMenu);
    setAcceptDrops(true);
    m_list->viewport()->installEventFilter(this);

    connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        if (!item) return;
        // A composite shot opens in the Editor, as the reference's does.
        if (const QString shot = item->data(kShotIdRole).toString(); !shot.isEmpty()) {
            emit compositeShotActivated(shot);
            return;
        }
        if (!m_manager || !item->data(Qt::UserRole).isValid()) {
            return;
        }
        const int index = item->data(Qt::UserRole).toInt();
        const QVector<media::MediaAsset> assets = m_manager->assets();
        if (index >= 0 && index < assets.size()) {
            emit mediaActivated(assets.at(index).filePath());
        }
    });
}

MediaPanel::~MediaPanel()
{
    // Frames being read finish first; their results then go nowhere.
    m_previewPool->clear();
    m_previewPool->waitForDone();
}

// A new manager (another project) starts a new epoch: undo records of the
// previous one then do nothing.
void MediaPanel::setMediaManager(media::MediaManager* manager)
{
    if (m_manager != manager) ++m_managerEpoch;
    m_manager = manager;
    refresh();
}

void MediaPanel::setUndoStack(QUndoStack* stack) { m_undoStack = stack; }

// Sets a media item's label color (an invalid color removes it), undoably.
void MediaPanel::setMediaLabel(const core::Identifier& id, const QColor& color)
{
    if (!m_manager) return;
    auto* asset = m_manager->assetByIdForEdit(id);
    if (!asset || asset->labelColor() == color) return;
    auto apply = [panel = QPointer<MediaPanel>(this), epoch = m_managerEpoch, id](const QColor& next) {
        if (!panel || panel->m_managerEpoch != epoch || !panel->m_manager) return;
        auto* target = panel->m_manager->assetByIdForEdit(id);
        if (!target) return;
        target->setLabelColor(next); panel->refresh(); emit panel->mediaMetadataModified();
    };
    auto* command = new MediaLabelCommand(std::move(apply), asset->labelColor(), color, tr("Set Media Label"));
    if (m_undoStack) m_undoStack->push(command);
    else { command->redo(); delete command; }
}

void MediaPanel::setMediaPixelAspect(const core::Identifier& id, bool overridden, int pixelAspect)
{
    if (!m_manager) return;
    const media::MediaAsset current = m_manager->assetById(id);
    if (!current.isValid()) return;
    media::MediaAsset edited = current;
    edited.setPixelAspectOverride(overridden, pixelAspect);
    setMediaOverrides(id, edited);
}

// Applies what Media Properties changed on an item as one undo step.
void MediaPanel::setMediaOverrides(const core::Identifier& id, const media::MediaAsset& edited)
{
    if (!m_manager) return;
    auto* asset = m_manager->assetByIdForEdit(id);
    if (!asset) return;
    const MediaOverrides before = MediaOverrides::of(*asset);
    const MediaOverrides after = MediaOverrides::of(edited);
    // The reference's History names (DataUtilities, FUN_14034cf70); several
    // changes at once go in as one step named after the dialog.
    const bool image = asset->kind() == media::MediaKind::Image;
    QStringList titles;
    if (!before.sameAspect(after))
        titles << (image ? QCoreApplication::translate("DataUtilities", "Set Image Pixel Aspect Ratio")
                         : QCoreApplication::translate("DataUtilities", "Set Media Pixel Aspect Ratio"));
    if (!before.sameRate(after))
        titles << QCoreApplication::translate("DataUtilities", "Set Media Frame Rate");
    if (!before.sameAlpha(after))
        titles << (image ? QCoreApplication::translate("DataUtilities", "Set Image Alpha")
                         : QCoreApplication::translate("DataUtilities", "Set Media Alpha"));
    if (before.levels != after.levels)
        titles << QCoreApplication::translate("DataUtilities", "Set Media Color Levels");
    if (before.space != after.space)
        titles << QCoreApplication::translate("DataUtilities", "Set Media Color Space");
    if (before.hardware != after.hardware)
        titles << QCoreApplication::translate("DataUtilities", "Set Media Hardware Acceleration");
    if (before.audioStream != after.audioStream)
        titles << tr("Set Media Audio Stream");
    if (titles.isEmpty()) return;
    auto apply = [panel = QPointer<MediaPanel>(this), epoch = m_managerEpoch,
                  id](const MediaOverrides& state) {
        if (!panel || panel->m_managerEpoch != epoch || !panel->m_manager) return;
        auto* target = panel->m_manager->assetByIdForEdit(id);
        if (!target) return;
        state.applyTo(*target);
        panel->refresh();
        emit panel->mediaMetadataModified();
    };
    const QString title = titles.size() == 1
        ? titles.first()
        : QCoreApplication::translate("biff::ui::media::MediaSettingsDialog", "Media Properties");
    auto* command = new MediaOverridesCommand(std::move(apply), before, after, title);
    if (m_undoStack) m_undoStack->push(command);
    else { command->redo(); delete command; }
}

// Media Properties of a video, image or sound; a relink chosen there is
// passed on.
void MediaPanel::showMediaProperties(const core::Identifier& id)
{
    if (!m_manager) return;
    const media::MediaAsset asset = m_manager->assetById(id);
    if (!asset.isValid()) return;
    MediaSettingsDialog dialog(asset, this);
    if (dialog.exec() != QDialog::Accepted) return;
    setMediaOverrides(id, dialog.result());
    if (!dialog.relinkPath().isEmpty()) emit relinkRequested(asset.filePath(), dialog.relinkPath());
}

// A 3D model's import settings and material edits, undoably; new import
// settings read the model again.
void MediaPanel::showModelProperties(const core::Identifier& id)
{
    if (!m_manager) return;
    const media::MediaAsset asset = m_manager->assetById(id);
    if (!asset.isValid() || asset.kind() != media::MediaKind::Model3D) return;
    struct State
    {
        model3d::ImportSettings settings;
        QVector<model3d::Material> materials;
    };
    const State before{m_manager->modelSettings(id), m_manager->modelMaterialEdits(id)};
    Model3DSettingsDialog dialog(asset.sourcePath(), before.settings, this, before.materials);
    if (dialog.exec() != QDialog::Accepted) return;
    const State after{dialog.settings(), dialog.editedMaterials()};
    bool sameMaterials = before.materials.size() == after.materials.size();
    for (int i = 0; sameMaterials && i < after.materials.size(); ++i)
        sameMaterials = before.materials.at(i).name == after.materials.at(i).name
                        && model3d::sameMaterialSettings(before.materials.at(i), after.materials.at(i));
    if (before.settings == after.settings && sameMaterials) return;
    // The edits first: a model read again with new settings takes them.
    const QString path = asset.sourcePath();
    const auto apply = [panel = QPointer<MediaPanel>(this), epoch = m_managerEpoch, id, path](const State& state) {
        if (!panel || panel->m_managerEpoch != epoch || !panel->m_manager) return;
        panel->m_manager->setModelMaterials(id, state.materials);
        if (panel->m_manager->modelSettings(id) != state.settings) panel->m_manager->importModel(path, state.settings);
        panel->refresh();
        emit panel->mediaMetadataModified();
    };
    class Command : public QUndoCommand
    {
    public:
        Command(std::function<void(const State&)> apply, State before, State after, const QString& text)
            : QUndoCommand(text), m_apply(std::move(apply)), m_before(std::move(before)), m_after(std::move(after)) {}
        void undo() override { m_apply(m_before); }
        void redo() override { m_apply(m_after); }
    private:
        std::function<void(const State&)> m_apply;
        State m_before, m_after;
    };
    auto* command = new Command(apply, before, after, dialog.windowTitle());
    if (m_undoStack) m_undoStack->push(command);
    else { command->redo(); delete command; }
}

void MediaPanel::refresh()
{
    rebuildList();
}

void MediaPanel::setCompositeShots(const QVector<CompositeShotEntry>& shots)
{
    m_shots = shots;
    m_listedDocuments.clear();
    for (const auto& shot : shots)
        if (!shot.previewPath.isEmpty()) m_listedDocuments.insert(shot.previewPath);
    rebuildList();
}

QString MediaPanel::selectedCompositeShotId() const
{
    const QListWidgetItem* item = m_list ? m_list->currentItem() : nullptr;
    return item && item->isSelected() ? item->data(kShotIdRole).toString() : QString();
}

// The path of the selected media item, or "".
QString MediaPanel::selectedFilePath() const
{
    const QListWidgetItem* item = m_list ? m_list->currentItem() : nullptr;
    return item && item->isSelected() ? item->data(Qt::UserRole + 1).toString() : QString();
}

// What follows the name in a row: kind, size, duration, pixel aspect, proxy.
QString MediaPanel::metadataText(const media::MediaAsset& asset) const
{
    QString meta = kindText(asset.kind());
    if (asset.frameSize().isValid() && !asset.frameSize().isEmpty()) {
        meta += QStringLiteral("  %1x%2").arg(asset.frameSize().width()).arg(asset.frameSize().height());
    }
    meta += QStringLiteral("  %1").arg(formatDuration(asset.durationSeconds()));
    // Non-square pixels: how much wider than tall each one is.
    if (asset.pixelAspectValue() != 1.0)
        meta += QStringLiteral("  PAR %1").arg(asset.pixelAspectValue(), 0, 'f', 2);
    if (asset.proxyMode() == media::ProxyMode::Performance) meta += QStringLiteral("  ") + tr("[Proxy: Performance]");
    if (asset.proxyMode() == media::ProxyMode::Quality) meta += QStringLiteral("  ") + tr("[Proxy: Quality]");
    return meta;
}

QStringList MediaPanel::detailLines(const media::MediaAsset& asset) const
{
    QStringList lines;
    const QSize size = asset.frameSize();
    const bool picture = asset.kind() == media::MediaKind::Video || asset.kind() == media::MediaKind::Image;
    if (picture && size.isValid() && !size.isEmpty())
        lines << tr("%1 x %2 pixels").arg(size.width()).arg(size.height());
    QString timing;
    if (asset.kind() == media::MediaKind::Video || asset.isImageSequence()) {
        timing = tr("%1 @ %2fps").arg(formatTimecode(asset.durationSeconds(), asset.frameRate()))
                     .arg(QString::number(asset.frameRate(), 'g', 4));
    } else if (asset.kind() == media::MediaKind::Audio || asset.kind() == media::MediaKind::Model3DAnimation) {
        timing = formatTimecode(asset.durationSeconds(), asset.frameRate());
    }
    // Its sound: the stream the asset plays (the first one by default).
    const QVector<media::AudioStreamInfo>& audio = asset.fileStreams().audio;
    if (!audio.isEmpty()) {
        const media::AudioStreamInfo& stream = audio.at(qBound(0, asset.audioStreamIndex(), int(audio.size()) - 1));
        const QString channels = stream.channels == 1 ? tr("mono")
                               : stream.channels == 2 ? tr("stereo")
                               : tr("%1 channels").arg(stream.channels);
        const QString sound = stream.sampleRate > 0 ? tr("%1 @ %2Hz").arg(channels).arg(stream.sampleRate) : channels;
        timing = timing.isEmpty() ? sound : timing + QStringLiteral(", ") + sound;
    }
    if (!timing.isEmpty()) lines << timing;
    if (asset.kind() == media::MediaKind::Model3D || asset.kind() == media::MediaKind::Model3DAnimation)
        lines.prepend(kindText(asset.kind()));
    QStringList flags;
    if (asset.pixelAspectValue() != 1.0) flags << QStringLiteral("PAR %1").arg(asset.pixelAspectValue(), 0, 'f', 2);
    if (asset.proxyMode() == media::ProxyMode::Performance) flags << tr("[Proxy: Performance]");
    if (asset.proxyMode() == media::ProxyMode::Quality) flags << tr("[Proxy: Quality]");
    if (!flags.isEmpty()) lines << flags.join(QStringLiteral("  "));
    return lines;
}

bool MediaPanel::partOfListedDocument(const media::MediaAsset& asset) const
{
    const QString path = asset.filePath();
    if (media::isImageLayerPath(path)) return m_listedDocuments.contains(media::imageLayerSource(path));
    if (!media::isPsdMarkerPath(path)) return false;
    // A layer's document; a source's, the one it is embedded in.
    QString document = media::psdDocumentOfPath(path);
    if (document == path) document = path.left(path.lastIndexOf(QLatin1String(media::kPsdSourceMarker)));
    return m_listedDocuments.contains(document);
}

QStringList MediaPanel::detailLines(const CompositeShotEntry& shot) const
{
    QStringList lines;
    if (shot.size.isValid()) lines << tr("%1 x %2 pixels").arg(shot.size.width()).arg(shot.size.height());
    lines << tr("%1 @ %2fps").arg(formatTimecode(shot.durationSeconds, shot.frameRate))
                 .arg(QString::number(shot.frameRate, 'g', 4));
    return lines;
}

QPixmap MediaPanel::stillPreview(const QString& path, const QString& readPath) const
{
    const QFileInfo info(media::imageLayerSource(media::psdFileOfPath(readPath)));
    const qreal ratio = m_list ? m_list->devicePixelRatioF() : 1.0;
    const QSize pixels = (QSizeF(kPreviewSize) * ratio).toSize();
    const QString key = QStringLiteral("media-preview:%1:%2:%3:%4")
                            .arg(path).arg(info.lastModified().toMSecsSinceEpoch()).arg(info.size()).arg(ratio);
    QPixmap preview;
    if (QPixmapCache::find(key, &preview)) return preview;
    QImage image;
    if (media::isPsdFile(info.filePath()) || media::isLayeredImageFile(info.filePath())) {
        // The image reader also understands virtual layers of a document.
        image = media::readStillImage(readPath);
        if (!image.isNull()) image = image.scaled(pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    } else {
        QImageReader reader(readPath);
        reader.setAutoTransform(true);
        const QSize size = reader.size();
        if (size.isValid()) reader.setScaledSize(size.scaled(pixels, Qt::KeepAspectRatio));
        image = reader.read();
    }
    if (image.isNull()) return {};
    preview = QPixmap::fromImage(image);
    preview.setDevicePixelRatio(ratio);
    QPixmapCache::insert(key, preview);
    return preview;
}

QPixmap MediaPanel::audioPreview(const media::MediaAsset& asset)
{
    const auto* peaks = m_audioPeaks->peaks(asset.filePath(), asset.audioStreamIndex());
    if (!peaks || peaks->isEmpty()) return {};
    QPixmap preview(kPreviewSize);
    preview.fill(QColor(39, 67, 55));
    QPainter painter(&preview);
    painter.setPen(QColor(93, 120, 104));
    const auto columns = media::waveformColumns(*peaks, 0, peaks->durationSeconds(),
                                               preview.width(), media::WaveformStyle::Rms, true);
    for (int x = 0; x < columns.size(); ++x)
        painter.drawLine(x, preview.height() - 1, x, qRound((1.0 - columns[x]) * (preview.height() - 1)));
    return preview;
}

QPixmap MediaPanel::videoPreview(const media::MediaAsset& asset, QListWidgetItem* item)
{
    const QFileInfo info(asset.sourcePath());
    const qreal ratio = m_list ? m_list->devicePixelRatioF() : 1.0;
    const QString key = QStringLiteral("media-preview:%1:%2:%3:%4")
                            .arg(asset.filePath()).arg(info.lastModified().toMSecsSinceEpoch()).arg(info.size()).arg(ratio);
    QPixmap preview;
    if (QPixmapCache::find(key, &preview)) return preview;
    if (!info.exists()) return {};
    // Filtering or regrouping can replace the row while a decode is running.
    const bool pending = m_pendingPreviews.contains(key);
    m_pendingPreviews.insert(key, m_list->indexFromItem(item));
    if (pending) return {};
    // A frame a tenth of the way in (at most five seconds): past a fade from
    // black, still the shot's opening.
    const double seconds = qMin(5.0, qMax(0.0, asset.durationSeconds() * 0.1));
    const QString path = asset.sourcePath();
    const bool hardware = asset.hardwareDecoding();
    const QSize pixels = (QSizeF(kPreviewSize) * ratio).toSize();
    QPointer<MediaPanel> self(this);
    m_previewPool->start([self, key, path, seconds, hardware, pixels, ratio] {
        QImage frame;
        {
            media::VideoDecoder decoder(path, 4000, hardware);
            if (decoder.isValid()) frame = decoder.frameAt(seconds);
        }
        if (!frame.isNull()) frame = frame.scaled(pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QMetaObject::invokeMethod(qApp, [self, key, frame, ratio] {
            if (self) self->videoPreviewReady(key, frame, ratio);
        }, Qt::QueuedConnection);
    });
    return {};
}

void MediaPanel::videoPreviewReady(const QString& key, const QImage& image, qreal ratio)
{
    const QPersistentModelIndex index = m_pendingPreviews.take(key);
    if (image.isNull()) return;          // the placeholder stays
    QPixmap preview = QPixmap::fromImage(image);
    preview.setDevicePixelRatio(ratio);
    QPixmapCache::insert(key, preview);
    if (index.isValid()) m_list->model()->setData(index, preview, kPreviewRole);
}

// Lists the shots and the media matching the search, keeping the selection.
// Missing files are shown in red; thumbnails of stills are cached by file.
void MediaPanel::rebuildList()
{
    const QString selectedPath = selectedFilePath();
    const QString selectedShot = selectedCompositeShotId();
    m_list->clear();
    m_removeButton->setEnabled(false);
    if (!m_manager) {
        m_countLabel->clear();
        return;
    }

    const QString filter = m_search->text().trimmed();
    const auto assets = m_manager->assets();
    struct Row {
        int index;
        QString group;
        QString type;
    };
    QVector<Row> rows;
    rows.reserve(assets.size());
    for (int i = 0; i < assets.size(); ++i) {
        const auto& asset = assets.at(i);
        if (!asset.fileName().contains(filter, Qt::CaseInsensitive) || partOfListedDocument(asset)) continue;
        QString group;
        if (m_groupMode == GroupMode::Folder) group = QFileInfo(asset.filePath()).dir().dirName();
        if (m_groupMode == GroupMode::Media) group = kindText(asset.kind());
        rows.append(Row{i, group, m_arrangeMode == ArrangeMode::Type ? kindText(asset.kind()) : QString()});
    }
    // Sort within each group so interleaved file names never split a folder into several sections.
    std::sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) {
        if (a.group != b.group) {
            const int order = a.group.compare(b.group, Qt::CaseInsensitive);
            return order ? order < 0 : a.group < b.group;
        }
        if (a.type != b.type) return a.type < b.type;
        return assets.at(a.index).fileName().compare(assets.at(b.index).fileName(), Qt::CaseInsensitive) < 0;
    });

    if (m_descending) std::reverse(rows.begin(), rows.end());

    // The project's composite shots come first, under their own heading once
    // there is media beside them.
    QVector<CompositeShotEntry> shots;
    for (const CompositeShotEntry& shot : m_shots)
        if (shot.name.contains(filter, Qt::CaseInsensitive)) shots.append(shot);
    std::sort(shots.begin(), shots.end(), [](const CompositeShotEntry& a, const CompositeShotEntry& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    if (!shots.isEmpty() && m_groupMode != GroupMode::None && !rows.isEmpty()) {
        auto* header = new QListWidgetItem(tr("Composite Shots"), m_list);
        header->setFlags(header->flags() & ~Qt::ItemIsSelectable & ~Qt::ItemIsDragEnabled);
    }
    if (m_descending) std::reverse(shots.begin(), shots.end());
    for (const CompositeShotEntry& shot : shots) {
        QString meta = tr("Composite Shot");
        if (shot.size.isValid()) meta += QStringLiteral("  %1x%2").arg(shot.size.width()).arg(shot.size.height());
        meta += QStringLiteral("  %1").arg(formatDuration(shot.durationSeconds));
        if (shot.primary) meta += QStringLiteral("  ") + tr("[Primary]");
        auto* item = new QListWidgetItem(QIcon(QStringLiteral(":/icons/render-timeline.svg")),
                                         shot.name + QStringLiteral("  ") + meta, m_list);
        item->setData(kShotIdRole, shot.id);
        item->setData(kPrimaryRole, shot.primary);
        item->setData(kNameRole, shot.name);
        item->setData(kDetailRole, detailLines(shot));
        item->setData(kPlaceholderRole, QStringLiteral(":/icons/media/file-comp-preview.svg"));
        if (m_thumbnailMode && !shot.previewPath.isEmpty())
            item->setData(kPreviewRole, stillPreview(shot.previewPath, shot.previewPath));
        item->setToolTip(shot.primary ? tr("%1 (primary composite shot for VEGAS integration)").arg(shot.name)
                                      : shot.name);
        if (shot.primary) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
        if (shot.id == selectedShot) m_list->setCurrentItem(item);
    }

    const bool showGroupHeaders = !rows.isEmpty() && rows.first().group != rows.last().group;
    QString currentGroup;
    for (const Row& row : std::as_const(rows)) {
        const int i = row.index;
        const auto& asset = assets.at(i);
        const QString& group = row.group;
        if (showGroupHeaders && !group.isEmpty() && group != currentGroup) {
            auto* header = new QListWidgetItem(group, m_list);
            header->setFlags(header->flags() & ~Qt::ItemIsSelectable & ~Qt::ItemIsDragEnabled);
            currentGroup = group;
        }
        const QString label = asset.fileName() + QStringLiteral("  ") + metadataText(asset);
        QListWidgetItem* item = new QListWidgetItem(label, m_list);
        item->setData(Qt::UserRole, i);
        item->setToolTip(asset.filePath());
        item->setData(Qt::UserRole + 1, asset.filePath()); // MIME payload on drag
        item->setData(Qt::UserRole + 2, asset.labelColor());
        const bool present = QFileInfo::exists(asset.sourcePath());
        if (!present) item->setForeground(QColor(210, 80, 70));
        item->setData(kNameRole, asset.fileName());
        item->setData(kDetailRole, detailLines(asset));
        // The picture: a still's or a sequence's first frame at once, a
        // video's frame when a worker has read it; the reference's framed
        // placeholder for the rest.
        QString placeholder = QStringLiteral(":/icons/media/file-video-preview.svg");
        switch (asset.kind()) {
        case media::MediaKind::Audio: placeholder = QStringLiteral(":/icons/media/file-audio-preview.svg"); break;
        case media::MediaKind::Model3D: placeholder = QStringLiteral(":/icons/media/file-3d-preview.svg"); break;
        case media::MediaKind::Model3DAnimation:
            placeholder = QStringLiteral(":/icons/media/file-3d-animation-preview.svg");
            break;
        case media::MediaKind::Composition: placeholder = QStringLiteral(":/icons/media/file-comp-preview.svg"); break;
        default: break;
        }
        if (!present) placeholder = QStringLiteral(":/icons/media/file-offline-preview.svg");
        item->setData(kPlaceholderRole, placeholder);
        if (m_thumbnailMode && present) {
            if (asset.kind() == media::MediaKind::Image || asset.isImageSequence()) {
                const QString readPath = asset.isImageSequence() ? asset.sourcePath() : asset.filePath();
                item->setData(kPreviewRole, stillPreview(readPath, readPath));
            } else if (asset.kind() == media::MediaKind::Video) {
                item->setData(kPreviewRole, videoPreview(asset, item));
            } else if (asset.kind() == media::MediaKind::Audio) {
                item->setData(kPreviewRole, audioPreview(asset));
            }
        }
        if (asset.labelColor().isValid() && !m_thumbnailMode) {
            QPixmap icon(QSize(12, 16)); icon.fill(Qt::transparent);
            QPainter painter(&icon);
            painter.fillRect(QRect(0, 0, 4, icon.height()), asset.labelColor());
            painter.end(); item->setIcon(QIcon(icon));
        }
        if (asset.filePath() == selectedPath) m_list->setCurrentItem(item);
    }
    for (const QString& folder : m_virtualFolders) {
        if (!folder.contains(filter, Qt::CaseInsensitive)) continue;
        auto* header = new QListWidgetItem(folder, m_list);
        header->setFlags(header->flags() & ~Qt::ItemIsSelectable & ~Qt::ItemIsDragEnabled);
        header->setToolTip(tr("Project media folder"));
    }
    m_countLabel->setText(tr("%1 item(s)").arg(rows.size() + shots.size()));
}

// A folder heading of the panel's own (not a folder on disk).
void MediaPanel::createFolder()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("New Folder"), tr("Folder name:"),
                                               QLineEdit::Normal, tr("New Folder"), &ok).trimmed();
    if (ok && !name.isEmpty() && !m_virtualFolders.contains(name)) {
        m_virtualFolders.append(name);
        rebuildList();
    }
}

// A shot's menu (open, properties, primary, save, delete) or a media item's
// (relink, properties, proxy, label).
void MediaPanel::showContextMenu(const QPoint& position)
{
    QListWidgetItem* item = m_list->itemAt(position);
    if (item && !item->data(kShotIdRole).toString().isEmpty()) {
        const QString id = item->data(kShotIdRole).toString();
        bool primary = false;
        for (const CompositeShotEntry& shot : m_shots)
            if (shot.id == id) primary = shot.primary;
        QMenu menu(this);
        QAction* open = menu.addAction(tr("Open"));
        QAction* properties = menu.addAction(tr("Composite Shot Properties..."));
        // The reference's own entry (FUN_1407582d0): one primary shot per
        // project, the one VEGAS Pro gets back.
        QAction* setPrimary = menu.addAction(tr("Set Primary Composite Shot"));
        setPrimary->setCheckable(true);
        setPrimary->setChecked(primary);
        setPrimary->setToolTip(tr("Set primary composite shot for VEGAS integration"));
        // FUN_1407137d0: the shot on its own, as a .vegfxcs.
        QAction* save = menu.addAction(tr("Save Composite Shot..."));
        menu.addSeparator();
        QAction* remove = menu.addAction(tr("Delete"));
        menu.setToolTipsVisible(true);
        QAction* chosen = menu.exec(m_list->viewport()->mapToGlobal(position));
        if (chosen == open) emit compositeShotActivated(id);
        else if (chosen == properties) emit compositeShotPropertiesRequested(id);
        else if (chosen == setPrimary) emit primaryCompositeShotRequested(id, !primary);
        else if (chosen == remove) emit compositeShotRemoveRequested(id);
        else if (chosen == save) emit compositeShotSaveRequested(id);
        return;
    }
    if (!item || !item->data(Qt::UserRole + 1).isValid()) return;
    const QString oldPath = item->data(Qt::UserRole + 1).toString();
    const auto asset = m_manager->assetByFilePath(oldPath);
    if (!asset.isValid()) return;
    QMenu menu(this);
    QAction* relink = menu.addAction(tr("Relink Media..."));
    // MediaActions "Properties": the MediaSettingsDialog.
    QAction* properties = asset.kind() == media::MediaKind::Video
                                  || asset.kind() == media::MediaKind::Image
                                  || asset.kind() == media::MediaKind::Audio
                                  || asset.kind() == media::MediaKind::Model3D
        ? menu.addAction(QCoreApplication::translate("biff::ui::media::MediaActions", "Properties"))
        : nullptr;
    if (properties) properties->setObjectName(QStringLiteral("mediaPropertiesAction"));
    if (asset.kind() == media::MediaKind::Video && !asset.isImageSequence()) {
        // Reference ProxyMediaMenu: None / Performance / Quality per asset.
        QMenu* proxy = menu.addMenu(tr("Proxy"));
        proxy->setObjectName(QStringLiteral("mediaProxyMenu"));
        const struct { media::ProxyMode mode; const char* text; } modes[] = {
            {media::ProxyMode::None, QT_TR_NOOP("None")},
            {media::ProxyMode::Performance, QT_TR_NOOP("Performance")},
            {media::ProxyMode::Quality, QT_TR_NOOP("Quality")},
        };
        for (const auto& entry : modes) {
            QAction* action = proxy->addAction(tr(entry.text));
            action->setCheckable(true);
            action->setChecked(asset.proxyMode() == entry.mode);
            connect(action, &QAction::triggered, this, [this, id = asset.id(), mode = entry.mode] {
                emit proxyModeRequested(id, mode);
            });
        }
    }
    // The eight labels of Options > Labels, by their names and colors there.
    QMenu* labels = menu.addMenu(tr("Media Label"));
    const char* names[] = {"Red", "Orange", "Yellow", "Green", "Cyan", "Blue", "Purple", "Pink"};
    const char* colors[] = {"#c94b4b", "#d9823b", "#d1b849", "#55a868", "#4aa6a6", "#4f78b8", "#8662b0", "#b95f8a"};
    const QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                             app::Settings::organizationName(), app::Settings::applicationName());
    for (int i = 0; i < 8; ++i) {
        const QString key = QStringLiteral("Options/Labels/%1/").arg(i + 1);
        QColor color(settings.value(key + "Color", colors[i]).toString());
        if (!color.isValid()) color = QColor(colors[i]);
        QPixmap swatch(12, 12); swatch.fill(color);
        QAction* action = labels->addAction(QIcon(swatch), settings.value(key + "Name",
            QCoreApplication::translate("openvegas::ui::OptionsDialog", names[i])).toString());
        action->setCheckable(true); action->setChecked(color == asset.labelColor());
        connect(action, &QAction::triggered, this, [this, id = asset.id(), color] { setMediaLabel(id, color); });
    }
    labels->addSeparator();
    connect(labels->addAction(tr("No Label")), &QAction::triggered, this,
            [this, id = asset.id()] { setMediaLabel(id, QColor()); });
    connect(labels->addAction(tr("Custom color…")), &QAction::triggered, this, [this, asset] {
        const QColor color = interfaceColor(asset.labelColor().isValid() ? asset.labelColor() : QColor(Qt::white), this, tr("Media Label"));
        if (color.isValid()) setMediaLabel(asset.id(), color);
    });
    QAction* chosen = menu.exec(m_list->viewport()->mapToGlobal(position));
    if (chosen && chosen == properties) {
        if (asset.kind() == media::MediaKind::Model3D) showModelProperties(asset.id());
        else showMediaProperties(asset.id());
        return;
    }
    if (chosen != relink) return;
    const QString newPath = QFileDialog::getOpenFileName(this, tr("Relink Media"),
                                                         QFileInfo(oldPath).absolutePath());
    if (!newPath.isEmpty()) emit relinkRequested(oldPath, newPath);
}

// Removes the selected media item from the project; a selected shot is
// handed to MainWindow to delete.
void MediaPanel::removeSelected()
{
    if (!m_manager || !m_list) {
        return;
    }
    QListWidgetItem* item = m_list->currentItem();
    if (!item) {
        return;
    }
    if (const QString shot = item->data(kShotIdRole).toString(); !shot.isEmpty()) {
        emit compositeShotRemoveRequested(shot);
        return;
    }
    if (!item->data(Qt::UserRole).isValid()) return;
    const int index = item->data(Qt::UserRole).toInt();
    const QVector<media::MediaAsset> assets = m_manager->assets();
    if (index < 0 || index >= assets.size()) {
        return;
    }
    const QString filePath = assets.at(index).filePath();
    m_manager->removeAsset(assets.at(index).id());
    rebuildList();
    emit mediaRemoved(filePath);
}

// A row's drag data: a shot's ID, or a media item's path (and its file URL,
// so other applications can take it too).
QMimeData* MediaPanel::dragData(const QListWidgetItem* item) const
{
    if (!item) return nullptr;
    if (const QString shot = item->data(kShotIdRole).toString(); !shot.isEmpty()) {
        auto* mime = new QMimeData;
        mime->setData(QString::fromLatin1(kCompositeShotMimeType), shot.toUtf8());
        return mime;
    }
    const QString path = item->data(Qt::UserRole + 1).toString();
    if (path.isEmpty()) return nullptr;
    auto* mime = new QMimeData;
    mime->setData(QString::fromLatin1(kMediaMimeType), path.toUtf8());
    if (QFileInfo(path).isFile()) mime->setUrls({QUrl::fromLocalFile(path)});
    return mime;
}

// Starts the drag of a row once the mouse moved far enough with the button
// down.
bool MediaPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (m_list && watched == m_list->viewport()) {
        if (event->type() == QEvent::MouseButtonPress) {
            const auto* press = static_cast<QMouseEvent*>(event);
            m_dragStart = press->position().toPoint();
            const QListWidgetItem* item = press->button() == Qt::LeftButton ? m_list->itemAt(m_dragStart) : nullptr;
            m_dragRow = item ? m_list->row(item) : -1;
        } else if (event->type() == QEvent::MouseMove && m_dragRow >= 0) {
            const auto* move = static_cast<QMouseEvent*>(event);
            if ((move->buttons() & Qt::LeftButton)
                && (move->position().toPoint() - m_dragStart).manhattanLength()
                       >= QApplication::startDragDistance()) {
                QMimeData* mime = dragData(m_list->item(m_dragRow));
                m_dragRow = -1;
                if (mime) {
                    auto* drag = new QDrag(this);
                    drag->setMimeData(mime);
                    drag->exec(Qt::CopyAction);
                    return true;
                }
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            m_dragRow = -1;
        }
    }
    return QDockWidget::eventFilter(watched, event);
}

void MediaPanel::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

// Files dropped on the panel are imported.
void MediaPanel::dropEvent(QDropEvent* event)
{
    const QMimeData* mime = event->mimeData();
    if (!mime || !mime->hasUrls()) {
        event->ignore();
        return;
    }
    QStringList paths;
    const QList<QUrl> urls = mime->urls();
    for (const QUrl& url : urls) {
        if (url.isLocalFile()) {
            paths.append(url.toLocalFile());
        }
    }
    if (paths.isEmpty()) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    emit importRequested(paths);
}

} // namespace ui
} // namespace openvegas
