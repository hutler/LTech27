#pragma once
#include "host.h"

class BrushCheck {
public:
    explicit BrushCheck(QString dir,QString mode={}) : directory_(std::move(dir)), mode_(std::move(mode)) {}
    bool advance(EditorHost& host);
private:
    QString directory_, id_, mode_;
    int frames_ = 0, initialRows_ = 0;
    bool scriptStarted_ = false, westSeen_ = false;
};

