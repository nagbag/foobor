
#pragma once
#include <QPushButton>

class DoubleClickButton1 : public QPushButton
{
    Q_OBJECT

public:
    using QPushButton::QPushButton;
signals:
    void doubleClicked();
protected:
    void mouseDoubleClickEvent(QMouseEvent *event) override;
};
