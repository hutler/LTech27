#pragma once
#include <QtPlugin>
#include <QJsonObject>
#include <QPointF>
#include <QVector3D>
#include <optional>

// Host-owned document. An absent value removes the record. A transaction ID belongs
// to one open gesture in this document and expires on commit or cancellation.
using EditId = quint64;
using Record = std::optional<QJsonObject>;
class DocumentEdits {
public:
    virtual ~DocumentEdits() = default;
    virtual Record record(const QString& id) const = 0;
    virtual EditId beginEdit(const QString& label) = 0;
    virtual bool write(EditId edit, const QString& id, const Record& value) = 0;
    virtual void commit(EditId edit) = 0;
    virtual void cancel(EditId edit) = 0;
};

// A plugin can keep this guard for a gesture or use it on the stack for a command.
// Destruction rolls back an unfinished preview while the document is still alive.
class ScopedEdit final {
public:
    ScopedEdit() = default;
    ScopedEdit(const ScopedEdit&) = delete;
    ScopedEdit& operator=(const ScopedEdit&) = delete;
    ~ScopedEdit() { cancel(); }
    explicit operator bool() const { return document_ != nullptr; }
    bool begin(DocumentEdits& document,const QString& label) {
        if (document_) return false;
        id_ = document.beginEdit(label);
        if (id_) document_ = &document;
        return id_ != 0;
    }
    bool write(const QString& id,const Record& value) {
        return document_ && document_->write(id_,id,value);
    }
    void commit() { if (document_) document_->commit(id_); document_ = nullptr; }
    void cancel() { if (document_) document_->cancel(id_); document_ = nullptr; }
private:
    DocumentEdits* document_ = nullptr;
    EditId id_ = 0;
};

struct ToolPointer {
    QPointF pixels;
    QVector3D origin, direction, hitPosition, hitNormal;
    QString hitId;
    bool hit = false;
};
class ToolContext {
public:
    virtual ~ToolContext() = default;
    virtual DocumentEdits& document() = 0;
    virtual float gridStep() const = 0;
    // face = axis * 2 + side (min=0, max=1), or -1 for the entire object.
    virtual void select(const QString& id, int face = -1) = 0;
};
class ViewportTool {
public:
    virtual ~ViewportTool() = default;
    virtual QString title() const = 0;
    virtual QString hint() const = 0;
    virtual bool press(ToolContext&, const ToolPointer&) = 0;
    virtual void move(ToolContext&, const ToolPointer&) = 0;
    virtual void release(ToolContext&, const ToolPointer&) = 0;
    virtual void cancel(ToolContext&) = 0;
};
#define LTECH_VIEWPORT_TOOL_IID "org.ltech27.editor.ViewportTool/1.0"
Q_DECLARE_INTERFACE(ViewportTool, LTECH_VIEWPORT_TOOL_IID)

