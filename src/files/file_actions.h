#pragma once

#include <QObject>
#include <QPointer>
#include <QVariantMap>

class QMimeData;

namespace HyprShelld {

class FileActions final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY clipboardChanged FINAL)
    Q_PROPERTY(bool cut READ cut NOTIFY clipboardChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)

public:
    explicit FileActions(QObject *parent = nullptr);
    void setEnabled(bool enabled);
    bool canPaste() const;
    bool cut() const;
    QString error() const { return error_; }

    Q_INVOKABLE bool copy(const QVariantList &sources, bool cut);
    Q_INVOKABLE bool copyPaths(const QVariantList &sources);
    Q_INVOKABLE QVariantList pasteSources();
    Q_INVOKABLE void consumeCut();
    Q_INVOKABLE QVariantMap dragData(const QVariantList &sources);
    Q_INVOKABLE QVariantList dropSources(const QVariantList &urls);
    Q_INVOKABLE void openTerminal(const QString &location);
    Q_INVOKABLE void clearError();

signals:
    void clipboardChanged();
    void errorChanged();

private:
    void setError(const QString &message);
    void updateClipboard();
    QStringList checkedPaths(const QVariantList &sources, bool allowRoot = false);

    bool enabled_ = false;
    QString error_;
    QPointer<const QMimeData> owned_;
    QVariantList originalSources_;
    bool ownedCut_ = false;
    bool preparedCut_ = false;
};

} // namespace HyprShelld
