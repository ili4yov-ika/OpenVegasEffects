#include "ui/TimelineWidget.h"
#include "composition/CompositionState.h"
#include "ui/CameraRule.h"
#include "ui/EffectPlacement.h"
#include "ui/TextureWarning.h"
#include "ui/Theme.h"
#include "ui/CompositionSettingsDialog.h"
#include "ui/TimelineParameterEditor.h"
#include "ui/TimelineValueGraphView.h"
#include "plugin/PluginManager.h"
#include "project/EffectPresets.h"
#include <QFileInfo>
#include <cmath>
#include <QDataStream>
#include <QDateTime>
#include <QTreeWidgetItemIterator>
#include <QTimer>
#include <QUndoStack>
#include <QMenu>
#include <QPolygonF>
#include <QSettings>
#include <QScrollBar>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QPixmap>
#include <QToolButton>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>

// TimelineWidget's editing: how changes made in the timeline reach the
// model and the undo stack, and the property editors of its tree's rows.
// An edit is bracketed by beginModelEdit and finishModelEdit, which compares
// the layers before and after and pushes one undo record when they differ;
// editLayer wraps a single change to one layer that way.

namespace openvegas::ui {
namespace {
using namespace composition;
// The shot's Composite Shot Properties, taken whole for Undo.
using CompositionSettings = CompositionSettingsDialog::Values;
class CompositionSettingsEdit : public QUndoCommand {
public:
    CompositionSettingsEdit(std::shared_ptr<Composition> comp, CompositionSettings before,
                            CompositionSettings after, std::function<void()> notify)
        : QUndoCommand(QObject::tr("Composition properties")), m_comp(std::move(comp)),
          m_before(before), m_after(after), m_notify(std::move(notify)) {}
    void undo() override { CompositionSettingsDialog::apply(m_before, *m_comp); m_notify(); }
    void redo() override { CompositionSettingsDialog::apply(m_after, *m_comp); m_notify(); }
private:
    std::shared_ptr<Composition> m_comp;
    CompositionSettings m_before, m_after;
    std::function<void()> m_notify;
};
// The undo record of a timeline edit: the layers before and after. The edit
// is already applied when the record is pushed, so the first redo does
// nothing.
class TimelineEdit : public QUndoCommand {
public:
    TimelineEdit(std::shared_ptr<Composition> comp, QVector<Layer> before, QVector<Layer> after,
                 QString title, std::function<void()> notify)
        : QUndoCommand(title), m_comp(std::move(comp)), m_before(std::move(before)),
          m_after(std::move(after)), m_notify(std::move(notify)) {}
    void redo() override { if (m_first) { m_first = false; return; } apply(m_after); }
    void undo() override { apply(m_before); }
private:
    void apply(const QVector<Layer>& layers) {
        while (!m_comp->layers().isEmpty()) m_comp->removeLayer(m_comp->layers().size() - 1);
        for (const auto& layer : layers) m_comp->insertLayer(m_comp->layers().size(), layer);
        m_notify();
    }
    bool m_first = true;
    std::shared_ptr<Composition> m_comp;
    QVector<Layer> m_before, m_after;
    std::function<void()> m_notify;
};

}

// Remembers the layers before an edit (also when a drag in the value graph
// starts).
void TimelineWidget::beginModelEdit()
{
    if (m_comp) { m_editBefore = m_comp->layers(); m_editPending = true; }
}
// Ends an edit: records it for undo under the title if anything changed,
// then rebuilds the tree (rebuild) or re-reads its values.
void TimelineWidget::finishModelEdit(const QString& title, bool rebuild)
{
    if (!m_comp || !m_editPending) return;
    m_editPending = false;
    const bool changed = composition::layerState(m_editBefore) != composition::layerState(m_comp->layers());
    if (changed && m_undoStack) {
        QPointer<TimelineWidget> guard(this);
        m_undoStack->push(new TimelineEdit(m_comp, m_editBefore, m_comp->layers(), title, [guard] {
            if (!guard) return;
            guard->refreshKeyFrames(); emit guard->keyFramesChanged();
        }));
    }
    m_editBefore.clear();
    if (!changed) return;
    if (rebuild) scheduleRefresh(); else refreshValues();
    m_canvas->update(); m_valueGraphView->update();
    emit keyFramesChanged();
}
// Adds a plug-in's effect to a clip; returns its index, or -1.
int TimelineWidget::addEffect(int layerIndex, int clipIndex, const plugin::EffectSpec& spec,
                              double seconds)
{
    if (!m_comp || layerIndex < 0 || layerIndex >= m_comp->layers().size()
        || m_comp->layers()[layerIndex].locked) {
        return -1;
    }
    int added = -1;
    editLayer(layerIndex, tr("Add %1").arg(spec.displayName),
              [&](composition::Layer& layer) {
        if (clipIndex < 0 || clipIndex >= layer.clips.size()) return;
        added = addEffectToClip(layer.clips[clipIndex], spec, seconds);
    }, true);
    return added;
}

// Adds the effects of a preset file (.hfpr) to a clip, their keys moved to
// where the clip starts; returns how many were added (0 with the reason).
int TimelineWidget::addPreset(int layerIndex, int clipIndex, const QString& presetPath, QString* error)
{
    if (!m_comp || layerIndex < 0 || layerIndex >= m_comp->layers().size()
        || m_comp->layers()[layerIndex].locked) {
        return -1;
    }
    const composition::Layer& layer = m_comp->layers()[layerIndex];
    if (clipIndex < 0 || clipIndex >= layer.clips.size()) return -1;
    const double fps = m_comp->fpsDenominator() > 0
        ? double(m_comp->fpsNumerator()) / m_comp->fpsDenominator() : 30.0;
    int result = project::PresetOk;
    QVector<composition::Effect> effects = project::effectPresetEffects(presetPath, fps, &result);
    if (effects.isEmpty()) {
        if (error) *error = project::effectPresetError(result);
        return 0;
    }
    // From the layer's start to the shot's frames, as a project is read.
    const int start = int(std::lround(layer.clips[clipIndex].startSeconds * fps));
    for (composition::Effect& effect : effects)
        for (auto it = effect.animation.begin(); it != effect.animation.end(); ++it) it->shift(start);
    editLayer(layerIndex, tr("Add %1").arg(QFileInfo(presetPath).completeBaseName()),
              [&](composition::Layer& target) {
        if (clipIndex < target.clips.size()) target.clips[clipIndex].effects += effects;
    }, true);
    return int(effects.size());
}

// One undoable change to one layer. Ignored while the tree is being rebuilt,
// when editors report the values they are given.
void TimelineWidget::editLayer(int index, const QString& title,
    const std::function<void(composition::Layer&)>& edit, bool rebuild)
{
    if (m_rebuilding || !m_comp || index < 0 || index >= m_comp->layers().size()) return;
    beginModelEdit(); edit(m_comp->layerRef(index)); finishModelEdit(title, rebuild);
}
// Switches a layer between 2D and 3D; the first 3D layer of a composition
// without a camera asks to add one.
void TimelineWidget::setLayerDimension(int index, composition::LayerDimension dimension)
{
    if (m_rebuilding || !m_comp || index < 0 || index >= m_comp->layers().size()
        || m_comp->layers()[index].locked) return;
    bool addCamera = false;
    if (dimension == LayerDimension::ThreeD && !compositionIs3D(*m_comp)) {
        if (!confirmAddCamera(this, AddCameraReason::SetDimension)) {
            scheduleRefresh();   // the toggle goes back to what the layer is
            return;
        }
        addCamera = true;
    }
    // One record for both, as the reference's "Set Layer Dimension(s)" does.
    beginModelEdit();
    if (addCamera) m_comp->insertLayer(m_comp->layers().size(), newCameraLayer(*m_comp));
    m_comp->layerRef(index).dimension = dimension;
    finishModelEdit(QCoreApplication::translate("CompositionTools", "Set Layer Dimension(s)"), true);
}
// Rebuilds the tree once, after the current event - never under the signal
// of a widget the rebuild would delete.
void TimelineWidget::scheduleRefresh()
{
    if (m_refreshPending) return;
    m_refreshPending = true;
    QTimer::singleShot(0, this, [this] { m_refreshPending = false; rebuildTree(); });
}
// Re-reads every row's value at the playhead and the key buttons.
void TimelineWidget::refreshValues()
{
    if (m_rebuilding) return;
    for (const auto& read : m_valueReaders) read();
    updateKeyButtons();
}
bool TimelineWidget::eventFilter(QObject* object, QEvent* event)
{
    if (object == m_canvas && event->type() == QEvent::Resize) {
        // The splitter settles after the outer page stack has been laid out.
        // Re-align the key controls whenever its track page changes width.
        QTimer::singleShot(0, this, &TimelineWidget::syncHeaderToTree);
    }
    if (object == m_valueGraphView && event->type() == QEvent::MouseButtonPress) beginModelEdit();
    // Single-letter editor shortcuts must leave text/numeric entry intact.
    if (event->type() == QEvent::ShortcutOverride) {
        auto* focus = QApplication::focusWidget();
        if (focus && isAncestorOf(focus) && (qobject_cast<QLineEdit*>(focus) || qobject_cast<QAbstractSpinBox*>(focus))) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::ShiftModifier) {
                event->accept(); return true;
            }
        }
    }
    return QDockWidget::eventFilter(object, event);
}
// Shows the rows matching the search, with their parents and everything
// under a matching row; the lanes follow the visible rows.
void TimelineWidget::applySearch()
{
    if (!m_tree) return;
    const QString filter = m_search->text().trimmed();
    std::function<bool(QTreeWidgetItem*, bool)> visit = [&](QTreeWidgetItem* item, bool ancestor) {
        const bool match = ancestor || filter.isEmpty() || item->text(0).contains(filter, Qt::CaseInsensitive);
        const bool propertyMatch = m_propertyFilter == PropertyFilter::All
            || item->data(0, kAnimatedRole).toBool()
            || (m_propertyFilter == PropertyFilter::Modified && item->data(0, kModifiedRole).toBool());
        bool childMatch = false;
        for (int i = 0; i < item->childCount(); ++i) childMatch = visit(item->child(i), match) || childMatch;
        const bool visible = (match && propertyMatch) || childMatch;
        item->setHidden(!visible);
        if ((!filter.isEmpty() || m_propertyFilter != PropertyFilter::All) && childMatch)
            item->setExpanded(true);
        return visible;
    };
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) visit(m_tree->topLevelItem(i), false);
    syncLanes();
}

// The editor of an effect parameter's row. A parameter the plug-in does not
// describe (an unknown effect) is edited as a number or text by its value.
// Writes from an editor of a tree that has since been rebuilt are dropped
// (m_treeGeneration).
void TimelineWidget::buildParameterEditor(QTreeWidgetItem* row, int layerIndex, int clipIndex, int effectIndex, int p)
{
    const auto& effect = m_comp->layers()[layerIndex].clips[clipIndex].effects[effectIndex];
    const auto spec = m_pluginManager ? m_pluginManager->spec(effect.pluginId) : plugin::EffectSpec{};
    plugin::EffectParameterSpec param = spec.parameters.value(p);
    if (param.name.isEmpty()) {
        param.name = QString::number(p); param.displayName = row->text(0);
        bool numeric = false; effect.parameterValues.value(p).toDouble(&numeric);
        param.type = numeric ? "double" : "string";
    }
    if (param.type == "mask") populateMaskChoices(param, m_comp->layers().at(layerIndex));
    if (param.type == "layer") {
        param.choices = {QString()};
        param.choiceValues = {QStringLiteral("00000000-0000-0000-0000-000000000000")};
        for (const auto& layer : m_comp->layers()) {
            param.choices.append(layer.name);
            param.choiceValues.append(layer.id.value());
        }
    }
    // Text's original enum strings remain its serialization vocabulary.
    if (effect.pluginId.value() == "text") {
        if (param.name == "strokeOrder") param.choices = {"Over Fill", "Under Fill", "Centered"};
        if (param.name == "caps") param.choices = {"None", "All Caps", "Small Caps", "Start Case", "Lower Case"};
        if (param.name == "script") param.choices = {"None", "Superscript", "Subscript"};
        if (param.name == "alignH") param.choices = {"Left", "Center", "Right", "Left Justify", "Center Justify", "Right Justify", "Justify"};
        if (param.name == "alignV") param.choices = {"Top", "Middle", "Bottom"};
    }
    const auto read = [this, layerIndex, clipIndex, effectIndex, p, param]() -> QVariant {
        auto* clip = m_comp ? m_comp->clipAt(layerIndex, clipIndex) : nullptr;
        if (!clip || effectIndex >= clip->effects.size()) return {};
        const auto value = clip->effects[effectIndex].parameterAt(p, currentFrame());
        return value.isValid() ? value : QVariant(param.defaultValue);
    };
    const int generation = m_treeGeneration;
    const auto write = [this, row, layerIndex, clipIndex, effectIndex, p, param, read, generation,
                        spec](QVariant value) {
        if (m_rebuilding || generation != m_treeGeneration) return;
        if (read().toString() == value.toString() || m_comp->layers()[layerIndex].locked) return;
        m_tree->setCurrentItem(row);
        editLayer(layerIndex, tr("Set %1").arg(param.displayName), [=](composition::Layer& layer) {
            auto& effect = layer.clips[clipIndex].effects[effectIndex];
            if (effect.isAnimated(p)) {
                auto& curve = effect.animation[p];
                if (auto* key = curve.keyAt(currentFrame())) key->value = value;
                else curve.set(currentFrame(), value);
            } else {
                if (effect.parameterValues.size() <= p) effect.parameterValues.resize(p + 1);
                effect.parameterValues[p] = value.toString();
            }
        });
        if (param.type == "layer") {
            warnIfOversizedTexture(window(), spec, *m_comp, value.toString(), m_media.get());
        }
    };
    auto* editor = timelineParameterEditor(m_tree, param,
        QStringLiteral("timelineParam_%1_%2_%3_%4").arg(layerIndex).arg(clipIndex).arg(effectIndex).arg(p), read, write, m_valueReaders);
    editor->setEnabled(!m_comp->layers()[layerIndex].locked && spec.renderable);
    m_tree->setItemWidget(row, 1, editor);
}

// The transform rows of a layer, for its dimension.
void TimelineWidget::buildTransformRows(QTreeWidgetItem* parent, int index)
{
    // A camera, a light and a point layer have a Target after Position
    // (LightLayer's and CameraLayer's transform: position, target,
    // orientation, rotations).
    const composition::Layer& layer = m_comp->layers()[index];
    const bool aims = layer.kind == composition::LayerKind::Camera || layer.kind == composition::LayerKind::Light
                      || layer.kind == composition::LayerKind::Point;
    for (auto prop : composition::transformPropertiesFor(layer.dimension)) {
        buildTransformRow(parent, index, prop);
        if (aims && prop == composition::TransformProperty::Position)
            buildTransformRow(parent, index, composition::TransformProperty::Target);
    }
}

// One transform property's row with an editor per axis - of the layer, or
// of a node of its 3D model. A value is set as a key when the property is
// animated, otherwise as its static value.
void TimelineWidget::buildTransformRow(QTreeWidgetItem* parent, int index,
                                       composition::TransformProperty prop,
                                       const QString& modelNode, const QVector3D& pivot)
{
    const auto& layer = m_comp->layers()[index];
    // A model node is always in the scene.
    const auto dimension = modelNode.isEmpty() ? layer.dimension : composition::LayerDimension::ThreeD;
    auto* row = new QTreeWidgetItem(parent, {QCoreApplication::translate("Transform", composition::transformPropertyName(prop, dimension))});
    row->setData(0, Qt::UserRole, index);
    row->setData(0, Qt::UserRole + 4, int(prop));
    if (!modelNode.isEmpty()) {
        row->setData(0, kModelNodeRole, modelNode);
        row->setData(0, kModelNodeRole + 1, QVariant::fromValue(pivot));
    }
    if (layer.transform.curve(prop, 0)) row->setIcon(0, QIcon(":/icons/key-frame-off.svg"));
    auto* axes = new QWidget(m_tree);
    auto* layout = new QHBoxLayout(axes); layout->setContentsMargins(0, 0, 0, 0); layout->setSpacing(2);
    const bool rotation = prop == composition::TransformProperty::Rotation
        || prop == composition::TransformProperty::RotationX || prop == composition::TransformProperty::RotationY;
    if (!modelNode.isEmpty()) {
        // The node's own transform, made when first changed (it starts where
        // the node is: position and anchor point at its pivot).
        const composition::LayerTransform resting =
            composition::restingModelNodeTransform(pivot.x(), pivot.y(), pivot.z());
        for (int axis = 0; axis < composition::axisCount(prop, dimension); ++axis) {
            plugin::EffectParameterSpec spec;
            spec.type = rotation ? "angle" : "double"; spec.decimals = 1; spec.displayName = row->text(0);
            if (rotation) spec.unit = QString(QChar(0x00b0));
            if (prop == composition::TransformProperty::Scale) spec.unit = "%";
            auto read = [this, index, prop, axis, modelNode, resting]() -> QVariant {
                const composition::ModelNodeTransform* node = m_comp->layers()[index].modelNode(modelNode);
                return (node ? node->transform : resting).valueAt(prop, axis, currentFrame());
            };
            const int generation = m_treeGeneration;
            auto write = [this, row, index, prop, axis, read, generation, modelNode, resting](QVariant value) {
                if (m_rebuilding || generation != m_treeGeneration) return;
                if (read().toDouble() == value.toDouble() || m_comp->layers()[index].locked) return;
                m_tree->setCurrentItem(row);
                editLayer(index, tr("Set %1").arg(row->text(0)), [=](composition::Layer& l) {
                    composition::ModelNodeTransform* node = l.modelNode(modelNode);
                    if (!node) {
                        l.modelNodes.append({modelNode, resting});
                        node = &l.modelNodes.last();
                    }
                    auto* curve = node->transform.curve(prop, axis);
                    if (curve && !curve->isEmpty()) curve->set(currentFrame(), value.toDouble());
                    else composition::setTransformValue(node->transform, prop, axis, value.toDouble());
                });
            };
            layout->addWidget(timelineParameterEditor(axes, spec,
                QStringLiteral("timelineModelNode_%1_%2_%3_%4").arg(index).arg(modelNode).arg(int(prop)).arg(axis),
                read, write, m_valueReaders), 1);
        }
        axes->setEnabled(!layer.locked);
        m_tree->setItemWidget(row, 1, axes);
        return;
    }
    for (int axis = 0; axis < composition::axisCount(prop, layer.dimension); ++axis) {
        plugin::EffectParameterSpec spec;
        spec.type = rotation ? "angle" : "double"; spec.decimals = 1; spec.displayName = row->text(0);
        if (rotation) spec.unit = QString(QChar(0x00b0));
        if (prop == composition::TransformProperty::Opacity || prop == composition::TransformProperty::Scale) spec.unit = "%";
        if (prop == composition::TransformProperty::Opacity) { spec.minimum = 0; spec.maximum = 100; }
        // The reference edits Level with a FloatEditor in "dB"; its range
        // comes from the property and is not recovered, so it is wide.
        if (prop == composition::TransformProperty::AudioLevel) {
            spec.unit = "dB"; spec.minimum = -100; spec.maximum = 20;
        }
        auto read = [this, index, prop, axis]() -> QVariant {
            const auto& l = m_comp->layers()[index];
            return prop == composition::TransformProperty::Opacity ? l.transform.opacityAt(currentFrame(), l.opacity) * 100.
                : l.transform.valueAt(prop, axis, currentFrame());
        };
        const int generation = m_treeGeneration;
        auto write = [this, row, index, prop, axis, read, generation](QVariant value) {
            if (m_rebuilding || generation != m_treeGeneration) return;
            if (read().toDouble() == value.toDouble() || m_comp->layers()[index].locked) return;
            m_tree->setCurrentItem(row);
            editLayer(index, tr("Set %1").arg(row->text(0)), [=](composition::Layer& l) {
                auto* curve = l.transform.curve(prop, axis);
                if (curve && !curve->isEmpty()) curve->set(currentFrame(), value.toDouble());
                else composition::setLayerTransformValue(l, prop, axis, value.toDouble());
            });
        };
        layout->addWidget(timelineParameterEditor(axes, spec,
            QStringLiteral("timelineTransform_%1_%2_%3").arg(index).arg(int(prop)).arg(axis), read, write, m_valueReaders), 1);
    }
    axes->setEnabled(!layer.locked);
    m_tree->setItemWidget(row, 1, axes);
}

// The keyframe curves of the current row - all axes of a transform
// property - that the key buttons act on; none for a locked layer.
QVector<composition::KeyFrameList*> TimelineWidget::selectedCurves()
{
    QVector<composition::KeyFrameList*> curves;
    if (!m_comp || !m_tree->currentItem()) return curves;
    auto* row = m_tree->currentItem();
    if (!row->data(0, Qt::UserRole).isValid()) return curves;
    const int index = row->data(0, Qt::UserRole).toInt();
    if (index < 0 || index >= m_comp->layers().size() || m_comp->layers()[index].locked) return curves;
    if (row->data(0, kLayerPropertyRole).isValid()) {
        if (auto* curve = composition::keyedLayerProperty(m_comp->layerRef(index),
                                                          row->data(0, kLayerPropertyRole).toString()).curve)
            curves.append(curve);
    } else if (row->data(0, kModelAnimationPropertyRole).isValid()) {
        if (auto* curve = modelAnimationCurve(m_comp->layerRef(index), row->data(0, kModelAnimationRole).toString(),
                                              row->data(0, kModelAnimationPropertyRole).toInt()))
            curves.append(curve);
    } else if (row->data(0, Qt::UserRole + 4).isValid()) {
        auto& layer = m_comp->layerRef(index);
        const auto prop = composition::TransformProperty(row->data(0, Qt::UserRole + 4).toInt());
        TimelineLane lane;
        lane.modelNode = row->data(0, kModelNodeRole).toString();
        if (auto* transform = laneTransform(layer, lane))
            for (int axis = 0; axis < composition::axisCount(prop, laneDimension(layer, lane)); ++axis)
                if (auto* c = transform->curve(prop, axis)) curves.append(c);
    } else if (auto* curve = selectedCurve()) curves.append(curve);
    return curves;
}
// Each animatable row's key icon (filled when it has keys), and the toolbar's
// key toggle and interpolation buttons for the key at the playhead.
void TimelineWidget::updateKeyButtons()
{
    if (!m_toggleKeyButton || !m_tree) return;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        auto* item = *it;
        if (item->icon(0).isNull()) continue;
        const int l = item->data(0, Qt::UserRole).toInt();
        if (!m_comp || l < 0 || l >= m_comp->layers().size()) continue;
        const auto& layer = m_comp->layers()[l];
        bool animated = false;
        bool modified = false;
        if (item->data(0, kLayerPropertyRole).isValid()) {
            const composition::KeyedLayerProperty property = composition::keyedLayerProperty(
                const_cast<composition::Layer&>(layer), item->data(0, kLayerPropertyRole).toString());
            animated = property.curve && !property.curve->isEmpty();
            if (m_propertyFilter == PropertyFilter::Modified) {
                composition::Layer defaults;
                defaults.kind = layer.kind;
                const auto initial = composition::keyedLayerProperty(defaults, item->data(0, kLayerPropertyRole).toString());
                modified = (initial.number && property.number && *initial.number != *property.number)
                        || (initial.color && property.color && *initial.color != *property.color);
            }
        } else if (item->data(0, kModelAnimationPropertyRole).isValid()) {
            const composition::KeyFrameList* curve = modelAnimationCurve(
                layer, item->data(0, kModelAnimationRole).toString(),
                item->data(0, kModelAnimationPropertyRole).toInt());
            animated = curve && !curve->isEmpty();
        } else if (item->data(0, Qt::UserRole + 4).isValid()) {
            TimelineLane lane;
            lane.modelNode = item->data(0, kModelNodeRole).toString();
            const composition::LayerTransform* transform = laneTransform(layer, lane);
            const auto prop = composition::TransformProperty(item->data(0, Qt::UserRole + 4).toInt());
            const auto dim = laneDimension(layer, lane);
            animated = transform && transform->isAnimated(prop, dim);
            if (transform && m_propertyFilter == PropertyFilter::Modified) {
                const composition::LayerTransform defaults;
                modified = prop == composition::TransformProperty::Opacity && layer.opacity != 1.0;
                for (int axis = 0; axis < composition::axisCount(prop, dim); ++axis)
                    modified |= transform->valueAt(prop, axis, 0) != defaults.valueAt(prop, axis, 0);
            }
        } else if (item->data(0, Qt::UserRole + 3).isValid()) {
            const int c = item->data(0, Qt::UserRole + 1).toInt();
            const int e = item->data(0, Qt::UserRole + 2).toInt();
            if (c < 0 || c >= layer.clips.size() || e < 0 || e >= layer.clips[c].effects.size()) continue;
            const auto& effect = layer.clips[c].effects[e];
            const int p = item->data(0, Qt::UserRole + 3).toInt();
            animated = effect.isAnimated(p);
            if (m_propertyFilter == PropertyFilter::Modified && m_pluginManager) {
                const auto spec = m_pluginManager->spec(effect.pluginId);
                modified = p < spec.parameters.size() && p < effect.parameterValues.size()
                    && effect.parameterValues.at(p) != spec.parameters.at(p).defaultValue;
            }
        }
        if (m_propertyFilter != PropertyFilter::All) item->setData(0, kAnimatedRole, animated);
        if (m_propertyFilter == PropertyFilter::Modified) item->setData(0, kModifiedRole, modified);
        item->setIcon(0, QIcon(animated ? ":/icons/key-frame-full.svg" : ":/icons/key-frame-off.svg"));
    }
    const auto curves = selectedCurves();
    const composition::KeyFrame* key = nullptr;
    for (auto* curve : curves) if ((key = curve->at(currentFrame()))) break;
    auto* row = m_tree->currentItem();
    const bool parameter = row && (row->data(0, Qt::UserRole + 3).isValid() || !curves.isEmpty());
    m_toggleKeyButton->setEnabled(parameter && m_comp && !m_comp->layers()[row->data(0, Qt::UserRole).toInt()].locked);
    m_toggleKeyButton->setCheckable(true);
    m_toggleKeyButton->setChecked(key != nullptr);
    m_toggleKeyButton->setIcon(QIcon(key ? ":/icons/key-frame-full.svg"
                                     : ":/icons/key-frame-off.svg"));
    for (auto* button : m_keyTypeButtons) {
        button->setEnabled(key != nullptr);
        button->setChecked(key && button->property("temporalType").toInt() == int(key->temporal));
    }
}

// The add effect (or behavior) menu of a layer's row, for its selected clip.
void TimelineWidget::showEffectMenu(int layer, bool behaviors, QWidget* anchor)
{
    if (!m_comp || !m_pluginManager || layer < 0 || layer >= m_comp->layers().size()) return;
    const auto* selected = m_tree->currentItem();
    const int clip = selected && selected->data(0, Qt::UserRole).toInt() == layer
        && selected->data(0, Qt::UserRole + 1).isValid()
        ? selected->data(0, Qt::UserRole + 1).toInt() : 0;
    QMenu menu(this);
    auto ids = behaviors
        ? m_pluginManager->pluginIdsByKind(plugin::PluginKind::BehaviorEffect)
        : m_pluginManager->allPluginIds();
    const auto behaviorIds = m_pluginManager->pluginIdsByKind(plugin::PluginKind::BehaviorEffect);
    std::sort(ids.begin(), ids.end(), [this](const auto& a, const auto& b) {
        return m_pluginManager->spec(a).displayName < m_pluginManager->spec(b).displayName;
    });
    for (const auto& id : ids) {
        const auto spec = m_pluginManager->spec(id);
        if (id.value() == "text" || (!behaviors && behaviorIds.contains(id))) continue;
        auto* action = menu.addAction(spec.displayName);
        action->setEnabled(spec.renderable && !m_comp->layers()[layer].locked && !m_comp->layers()[layer].clips.isEmpty());
        action->setToolTip(spec.unavailableReason);
        connect(action, &QAction::triggered, this, [this, layer, clip, spec] {
            editLayer(layer, tr("Add %1").arg(spec.displayName), [spec, clip](composition::Layer& l) {
                if (clip < 0 || clip >= l.clips.size()) return;
                ui::addEffectToClip(l.clips[clip], spec, l.clips[clip].startSeconds);
            }, true);
        });
    }
    if (menu.isEmpty()) { auto* item = menu.addAction(tr("No compatible effects installed")); item->setEnabled(false); }
    menu.setToolTipsVisible(true);
    menu.exec(anchor->mapToGlobal(QPoint(0, anchor->height())));
}

// Composite Shot Properties for the shown shot, as one undo step.
void TimelineWidget::editCompositionProperties()
{
    if (!m_comp) return;
    const CompositionSettings before = CompositionSettingsDialog::fromComposition(*m_comp);
    // Match Timeline takes the editor timeline's format; without one set,
    // the shot's own.
    CompositionSettings timeline = before;
    if (m_matchFormat.width > 0) timeline = m_matchFormat;
    CompositionSettingsDialog dialog(before, timeline, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const CompositionSettings after = dialog.values();
    if (after == before) return;
    const QPointer<TimelineWidget> self(this);
    auto notify = [self] {
        if (!self) return;
        self->m_canvas->setComposition(self->m_comp); self->m_valueGraphView->setComposition(self->m_comp);
        self->setPlayheadPosition(qMin(self->playhead(), self->m_comp->durationSeconds()));
        self->refreshValues();
        emit self->compositionPropertiesChanged();
    };
    if (m_undoStack) m_undoStack->push(new CompositionSettingsEdit(m_comp, before, after, notify));
    else { CompositionSettingsDialog::apply(after, *m_comp); notify(); }
}

// The editor timeline's format, for the dialog's Match Timeline.
void TimelineWidget::setMatchFormat(int width, int height, int fpsNumerator, int fpsDenominator)
{
    m_matchFormat.width = width;
    m_matchFormat.height = height;
    m_matchFormat.fpsNumerator = fpsNumerator;
    m_matchFormat.fpsDenominator = qMax(1, fpsDenominator);
}

// Sets the shot's duration (at least one frame), undoably.
void TimelineWidget::setCompositionDuration(double seconds)
{
    if (!m_comp || !qIsFinite(seconds)) {
        return;
    }
    const double fps = m_comp->fpsDenominator() > 0
                           ? double(m_comp->fpsNumerator()) / m_comp->fpsDenominator()
                           : 30.0;
    const double duration = qMax(fps > 0.0 ? 1.0 / fps : 0.001, seconds);
    const CompositionSettings before = CompositionSettingsDialog::fromComposition(*m_comp);
    CompositionSettings after = before;
    if (qFuzzyCompare(before.durationSeconds + 1.0, duration + 1.0)) {
        return;
    }
    after.durationSeconds = duration;
    const QPointer<TimelineWidget> self(this);
    auto notify = [self] {
        if (!self) return;
        self->m_canvas->setComposition(self->m_comp);
        self->m_valueGraphView->setComposition(self->m_comp);
        self->setPlayheadPosition(qMin(self->playhead(), self->m_comp->durationSeconds()));
        self->refreshValues();
        emit self->compositionPropertiesChanged();
    };
    if (m_undoStack) {
        m_undoStack->push(new CompositionSettingsEdit(m_comp, before, after, notify));
    } else {
        CompositionSettingsDialog::apply(after, *m_comp);
        notify();
    }
}

void TimelineWidget::selectAllRows()
{
    if (!m_tree) {
        return;
    }
    m_tree->selectAll();
}

// Masks drawn in the viewer: a shape in its bounds, or a freehand outline.
void TimelineWidget::addMaskToLayer(int layerIndex, composition::MaskShape shape,
                                    const QRectF& bounds)
{
    if (bounds.isEmpty()) return;
    editLayer(layerIndex, tr("Add mask"), [shape, bounds](composition::Layer& layer) {
        composition::LayerMask mask;
        mask.name = QObject::tr("Mask %1").arg(layer.masks.size() + 1);
        mask.shape = shape;
        mask.bounds = bounds.normalized();
        layer.masks.append(mask);
    }, true);
}

QString TimelineWidget::selectedMaskId() const
{
    const auto* row = m_tree->currentItem();
    return row ? row->data(0, kMaskIdRole).toString() : QString();
}

void TimelineWidget::setMaskPointType(int layerIndex, const QString& id, const QVector<int>& indices, bool curved)
{
    if (!m_comp || layerIndex < 0 || layerIndex >= m_comp->layers().size()
        || m_comp->layers()[layerIndex].locked || indices.isEmpty()) return;
    editLayer(layerIndex, tr("Mask shape"), [&](composition::Layer& layer) {
        for (auto& mask : layer.masks) {
            if (mask.id.value() != id || mask.shape != composition::MaskShape::Freehand) continue;
            for (int i : indices) {
                if (i < 0 || i >= mask.points.size()) continue;
                if (!curved) mask.curvedPoints.removeOne(i);
                else if (!mask.curvedPoints.contains(i)) mask.curvedPoints.append(i);
            }
            std::sort(mask.curvedPoints.begin(), mask.curvedPoints.end());
        }
    });
}

void TimelineWidget::addFreehandMaskToLayer(int layerIndex, const QVector<QPointF>& points)
{
    if (points.size() < 3) return;
    editLayer(layerIndex, tr("Add freehand mask"), [points](composition::Layer& layer) {
        composition::LayerMask mask;
        mask.name = QObject::tr("Mask %1").arg(layer.masks.size() + 1);
        mask.shape = composition::MaskShape::Freehand;
        mask.points = points;
        mask.bounds = QPolygonF(points).boundingRect();
        layer.masks.append(mask);
    }, true);
}

// Stores the path a motion track analysis found.
void TimelineWidget::setMotionTrackData(int layerIndex, int trackIndex,
                                        const composition::KeyFrameList& xCurve,
                                        const composition::KeyFrameList& yCurve)
{
    editLayer(layerIndex, tr("Analyze motion track"), [=](composition::Layer& layer) {
        if (trackIndex < 0 || trackIndex >= layer.motionTracks.size()) return;
        layer.motionTracks[trackIndex].xCurve = xCurve;
        layer.motionTracks[trackIndex].yCurve = yCurve;
    }, true);
}
}
