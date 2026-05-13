#include "artwidget.h"
#include <QPainter>

ArtWidget::ArtWidget(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(100, 100);
    setStyleSheet("background:#1a1a1a;"); // change
}

void ArtWidget::setPixmap(const QPixmap &pixmap)
{
    m_pixmap = pixmap;
    update(); // triggers a repaint
}

void ArtWidget::clear()
{
    m_pixmap = QPixmap();
    update();
}

void ArtWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    if (m_pixmap.isNull()) {
        painter.setPen(QColor("#888"));
        painter.drawText(rect(), Qt::AlignCenter, "No track playing");
        return;
    }

    // Scale pixmap to fit, keeping aspect ratio, centred
    QPixmap scaled = m_pixmap.scaled(size(), Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation);
    QPoint offset((width()  - scaled.width())  / 2,
                  (height() - scaled.height()) / 2);
    painter.drawPixmap(offset, scaled);
}
