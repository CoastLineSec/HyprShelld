#pragma once

#include <QAbstractListModel>
#include <QVariantMap>
#include <memory>

namespace HyprShelld {

class FilePreferences;

class FileModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(QVariantList places READ places CONSTANT)
    Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY pathChanged)
    Q_PROPERTY(bool canBack READ canBack NOTIFY stateChanged)
    Q_PROPERTY(bool canForward READ canForward NOTIFY stateChanged)
    Q_PROPERTY(bool canUp READ canUp NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(bool mutating READ mutating NOTIFY stateChanged)
    Q_PROPERTY(bool valid READ valid NOTIFY stateChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString sortKey READ sortKey NOTIFY sortChanged)
    Q_PROPERTY(QVariantMap viewOptions READ viewOptions NOTIFY viewOptionsChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(QString availableSpace READ availableSpace NOTIFY stateChanged)
    Q_PROPERTY(QString folderIdentity READ folderIdentity NOTIFY stateChanged)
    Q_PROPERTY(bool descending READ descending NOTIFY sortChanged)

public:
    explicit FileModel(QObject *parent = nullptr);
    ~FileModel() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const;
    QString path() const;
    QVariantList places() const;
    QVariantList breadcrumbs() const;
    bool canBack() const;
    bool canForward() const;
    bool canUp() const;
    bool busy() const;
    bool mutating() const;
    bool valid() const;
    bool showHidden() const;
    QString error() const;
    QString sortKey() const;
    bool descending() const;
    void setEnabled(bool enabled);
    void setShowHidden(bool show);
    QString availableSpace() const;
    QString folderIdentity() const;
    QString filter() const;
    void setFilter(const QString &text);
    void setPreferences(FilePreferences *preferences);
    QVariantMap viewOptions() const;
    Q_INVOKABLE void modifyView(const QVariantMap &changes);
    Q_INVOKABLE void resetView();

    Q_INVOKABLE void start();
    Q_INVOKABLE QObject *archive(QObject *owner);
    Q_INVOKABLE QObject *storage(QObject *owner);
    Q_INVOKABLE QObject *drives(QObject *owner);
    Q_INVOKABLE QObject *createPane(QObject *owner, const QString &location);
    Q_INVOKABLE QVariantList rowsNamed(const QStringList &names) const;
    Q_INVOKABLE void navigate(const QString &location);
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void sortBy(const QString &key);
    Q_INVOKABLE void clearError();
    Q_INVOKABLE QString previewText(int row) const;
    Q_INVOKABLE QVariantMap entry(int row) const;
    // Selection snapshots use the displayed list only. Verify sources again before queueing work.
    Q_INVOKABLE QVariantList snapshot(const QVariantList &rows) const;
    Q_INVOKABLE QVariantList reselect(const QVariantList &saved) const;
    Q_INVOKABLE QVariantList sources(const QVariantList &rows);
    Q_INVOKABLE QVariantMap destination(int row);
    Q_INVOKABLE void rememberSelection(int row);
    Q_INVOKABLE void activate(int row);
    Q_INVOKABLE void openWith(int row);

    // A row of -1 starts a new folder. Other rows bind the dialog to the listed item.
    Q_INVOKABLE bool beginEdit(int row);
    Q_INVOKABLE void cancelEdit();
    Q_INVOKABLE void createFolder(const QString &name);
    Q_INVOKABLE void renameItem(const QString &oldName, const QString &newName);

signals:
    void stateChanged();
    void enabledChanged(bool enabled);
    void pathChanged();
    void countChanged();
    void showHiddenChanged();
    void errorChanged();
    void sortChanged();
    void filterChanged();
    void viewOptionsChanged();
    void selectRow(int row);
    void documentRequested(const QString &path);
    void chooseApplication(const QString &path);
    void itemChanged(const QVariantMap &output, const QString &oldName);
    void mutationFinished(const QString &error);

private:
    struct State;
    std::unique_ptr<State> d;

    void setError(const QString &message);
    void load(const QString &location, int historyIndex);
    void open(int row, bool choose);
    void submitNameChange(const QString &oldName, const QString &newName);
};

} // namespace HyprShelld
