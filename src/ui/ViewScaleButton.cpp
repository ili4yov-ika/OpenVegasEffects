#include "ui/ViewScaleButton.h"

#include <QAction>
#include <QHBoxLayout>
#include <QMenu>
#include <QToolButton>
#include <QtGlobal>

namespace openvegas {
namespace ui {

namespace {

// "Zoom to Fit" action label (reference viewer command #40).
const char kFitText[] = QT_TRANSLATE_NOOP("openvegas::ui::ViewScaleButton", "Fit");
// Reference viewer zoom ladder: fit, then fixed percentages.
const int kZoomSteps[] = {12, 25, 50, 75, 100, 150, 200};

} // namespace

ViewScaleButton::ViewScaleButton(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("ViewScaleButton"));

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    m_labelButton = new QToolButton(this);
    m_labelButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_labelButton->setIcon(QIcon(QStringLiteral(":/icons/zoom-fit.svg")));
    m_labelButton->setIconSize(QSize(15, 15));
    m_labelButton->setToolTip(tr(kFitText));
    auto* popup = new QMenu(m_labelButton);
    connect(popup, &QMenu::triggered, this, [this](QAction* action) {
        if (!action->data().isValid()) return;
        const int percent = action->data().toInt(); // -1 => fit
        setZoomPercent(percent);
    });
    auto addFit = popup->addAction(tr("Fit"));
    addFit->setData(-1);
    popup->addSeparator();
    for (int step : kZoomSteps) {
        QAction* action = popup->addAction(tr("%1%").arg(step));
        action->setData(step);
    }
    popup->addSeparator();
    popup->addAction(QStringLiteral("+"), this, &ViewScaleButton::zoomIn);
    popup->addAction(QStringLiteral("−"), this, &ViewScaleButton::zoomOut);
    m_labelButton->setMenu(popup);
    m_labelButton->setPopupMode(QToolButton::InstantPopup);
    // Named so the theme can place its menu indicator beside the label rather
    // than in the corner underneath it.
    m_labelButton->setObjectName(QStringLiteral("viewScaleLabel"));
    m_labelButton->setMinimumWidth(96);
    layout->addWidget(m_labelButton);
    updateButtonText();
}

void ViewScaleButton::setFitPercent(double percent)
{
    m_fitPercent = percent;
    if (isFit()) updateButtonText();
}

void ViewScaleButton::setZoomPercent(int percent)
{
    if (m_zoomPercent == percent)
        return;
    m_zoomPercent = percent;
    updateButtonText();
    emit zoomPercentChanged(percent);
}

void ViewScaleButton::zoomIn()
{
    setZoomPercent(qBound(1, qRound((isFit() ? m_fitPercent : m_zoomPercent) * 1.25), 1600));
}

void ViewScaleButton::zoomOut()
{
    setZoomPercent(qMax(1, qRound((isFit() ? m_fitPercent : m_zoomPercent) * .8)));
}

void ViewScaleButton::updateButtonText()
{
    m_labelButton->setText(isFit() ? QStringLiteral("(%1%)").arg(m_fitPercent, 0, 'f', 1)
                                   : QStringLiteral("%1%").arg(m_zoomPercent));
}

} // namespace ui
} // namespace openvegas
