#pragma once
#include <QApplication>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QLineEdit>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QPainter>
#include <QtMath>
#include <cmath>

namespace openvegas::ui {
// Keep the numeric field authoritative, including complete revolutions.
class AngleDial final : public QWidget
{
public:
    AngleDial(QDoubleSpinBox* spin, bool radians, QWidget* parent)
        : QWidget(parent), m_spin(spin), m_turn(radians ? 2 * qDegreesToRadians(180.) : 360.)
    {
        setObjectName(QStringLiteral("angleDial"));
        setFixedSize(18, 18);
        setCursor(Qt::PointingHandCursor);
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { refresh(); });
    }
    void refresh()
    {
        const double value = m_spin->value();
        setToolTip(QStringLiteral("%1× %2%3 (%4%3)")
            .arg(std::trunc(value / m_turn)).arg(std::fmod(value, m_turn), 0, 'f', m_spin->decimals())
            .arg(m_spin->suffix()).arg(value));
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(width() / 2., height() / 2.);
        painter.setPen(QPen(palette().color(QPalette::WindowText), 1.4));
        painter.drawEllipse(QPointF(), 7., 7.);
        painter.rotate(360. * m_spin->value() / m_turn);
        painter.drawLine(QPointF(), QPointF(0., -7.));
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return QWidget::mousePressEvent(e);
        m_lastAngle = angle(e->position());
        m_value = m_spin->value();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!(e->buttons() & Qt::LeftButton)) return;
        const double current = angle(e->position());
        const double delta = std::remainder(current - m_lastAngle, 360.);
        m_lastAngle = current;
        m_value = qBound(m_spin->minimum(), m_value + delta * m_turn / 360., m_spin->maximum());
        m_spin->setValue(m_value);
    }
private:
    double angle(QPointF p) const
    {
        return qRadiansToDegrees(std::atan2(p.y() - height() / 2., p.x() - width() / 2.));
    }
    QDoubleSpinBox* m_spin;
    const double m_turn;
    double m_lastAngle = 0., m_value = 0.;
};

// The reference uses Integer/DoubleScrubberSpinBox. Normal typing and arrow
// buttons are retained; dragging the value adjusts it without opening a dialog.
template<class Base> class TextScrubber : public Base
{
public:
    explicit TextScrubber(QWidget* parent = nullptr) : Base(parent)
    {
        this->lineEdit()->installEventFilter(this);
        this->setKeyboardTracking(false);
    }
    ~TextScrubber() override { endDrag(); }
protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (object == this->lineEdit()) {
            if (event->type() == QEvent::MouseButtonPress) {
                auto* mouse = static_cast<QMouseEvent*>(event);
                if (mouse->button() == Qt::LeftButton) {
                    m_pressed = true;
                    m_start = mouse->globalPosition();
                    m_value = this->value();
                }
            } else if (event->type() == QEvent::MouseMove && m_pressed) {
                auto* mouse = static_cast<QMouseEvent*>(event);
                const double delta = mouse->globalPosition().x() - m_start.x();
                if (!m_dragging && std::abs(delta) >= QApplication::startDragDistance()) {
                    m_dragging = true;
                    QApplication::setOverrideCursor(Qt::SizeHorCursor);
                }
                if (m_dragging) {
                    const double speed = mouse->modifiers().testFlag(Qt::ShiftModifier) ? 0.1
                                       : mouse->modifiers().testFlag(Qt::ControlModifier) ? 10.0 : 1.0;
                    const double value = m_value + std::round(delta / 2.0) * this->singleStep() * speed;
                    this->setValue(value);
                    return true;
                }
            } else if (event->type() == QEvent::MouseButtonRelease) {
                auto* mouse = static_cast<QMouseEvent*>(event);
                const bool invert = m_pressed && !m_dragging && !this->isReadOnly()
                    && mouse->button() == Qt::LeftButton && mouse->modifiers() == Qt::ControlModifier
                    && -m_value >= this->minimum() && -m_value <= this->maximum();
                const bool dragged = m_dragging;
                endDrag();
                if (invert) this->setValue(-m_value);
                if (dragged || invert) { emit this->editingFinished(); return true; }
            } else if (event->type() == QEvent::KeyPress
                       && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && m_dragging) {
                this->setValue(m_value);
                endDrag();
                emit this->editingFinished();
                return true;
            } else if (event->type() == QEvent::FocusOut || event->type() == QEvent::Hide) {
                endDrag();
            }
        }
        return Base::eventFilter(object, event);
    }
    void wheelEvent(QWheelEvent* event) override
    {
        // Scrolling the panel must not accidentally edit a value under the mouse.
        if (this->hasFocus()) Base::wheelEvent(event);
        else event->ignore();
    }
private:
    void endDrag()
    {
        if (m_dragging) QApplication::restoreOverrideCursor();
        m_dragging = false;
        m_pressed = false;
    }
    bool m_pressed = false;
    bool m_dragging = false;
    QPointF m_start;
    double m_value = 0;
};
}
