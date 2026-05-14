#include "doubleClick.h"

void DoubleClickButton1::mouseDoubleClickEvent(QMouseEvent * /*event*/)
{
    emit doubleClicked();
}
