#pragma once
#include "host.h"

class DockCheck {
public:
    DockCheck(bool restore, QString directory) : restore_(restore), directory_(std::move(directory)) {}
    bool advance(EditorHost& host);
private:
    void sample(EditorHost& host, const QString& name);
    bool restore_;
    QString directory_;
    QScreen* targetScreen_ = nullptr;
    int frames_ = 0;
};

