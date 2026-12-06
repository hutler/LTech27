#pragma once
#include "brush_geometry.h"
#include "tool_api.h"
#include <QJsonArray>
#include <cmath>

inline std::optional<BoxBounds> boxGeometry(const Record& value) {
    if (!value || value->value("type") != "BoxBrush") return {};
    const auto low = value->value("min").toArray(), high = value->value("max").toArray();
    if (low.size() != 3 || high.size() != 3) return {};
    BoxBounds box;
    for (int axis = 0; axis < 3; ++axis) {
        if (!low[axis].isDouble() || !high[axis].isDouble()) return {};
        box.low[axis] = float(low[axis].toDouble());
        box.high[axis] = float(high[axis].toDouble());
        if (!std::isfinite(box.low[axis]) || !std::isfinite(box.high[axis]) ||
            box.low[axis] >= box.high[axis]) return {};
    }
    return box;
}
inline QJsonObject withBounds(QJsonObject value, const BoxBounds& box) {
    value["min"] = QJsonArray{box.low[0],box.low[1],box.low[2]};
    value["max"] = QJsonArray{box.high[0],box.high[1],box.high[2]};
    return value;
}

