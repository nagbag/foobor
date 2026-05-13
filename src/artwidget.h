#pragma once

#include <QWidget>
#include <QPixmap>

// A widget that always draws a pixmap scaled to fill its own size.
// No messing with QLabel or resizeEvent needed — Qt calls paintEvent
// automatically whenever the widget is resized.
class ArtWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ArtWidget(QWidget *parent = nullptr);
    void setPixmap(const QPixmap &pixmap);
    void clear();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QPixmap m_pixmap;
};
