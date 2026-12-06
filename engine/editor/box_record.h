#pragma once
#include "brush_geometry.h"
#include "document_edits.h"
#include <cmath>

inline std::optional<BoxBounds> boxGeometry(const Record& value) {
    if (!value || !value->contains("type") || value->at("type") != "BoxBrush" ||
        !value->contains("min") || !value->contains("max")) return {};
    const auto& low = value->at("min");
    const auto& high = value->at("max");
    if (!low.is_array() || !high.is_array() || low.size() != 3 || high.size() != 3) return {};
    BoxBounds box;
    for (int axis = 0; axis < 3; ++axis) {
        if (!low[axis].is_number() || !high[axis].is_number()) return {};
        box.low[axis] = float(low[axis].get<double>());
        box.high[axis] = float(high[axis].get<double>());
        if (!std::isfinite(box.low[axis]) || !std::isfinite(box.high[axis]) ||
            box.low[axis] >= box.high[axis]) return {};
    }
    return box;
}
inline Json withBounds(Json value, const BoxBounds& box) {
    value["min"] = Json{box.low[0],box.low[1],box.low[2]};
    value["max"] = Json{box.high[0],box.high[1],box.high[2]};
    return value;
}

