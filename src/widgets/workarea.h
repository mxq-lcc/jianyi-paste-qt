#pragma once

#include <QRect>

namespace jy::ui {

inline QPoint boundedPosition(const QRect &area, QSize size, QPoint pos)
{
    return {qBound(area.left(), pos.x(), area.left() + qMax(0, area.width() - size.width())),
            qBound(area.top(), pos.y(), area.top() + qMax(0, area.height() - size.height()))};
}

} // namespace jy::ui
