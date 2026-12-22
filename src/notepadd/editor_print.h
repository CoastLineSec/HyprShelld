#pragma once

#include "pdf_export.h"
#include "print_layout.h"

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>

#include <optional>

namespace HyprShelld {
class EditorTabs;

class EditorPrint final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY changed)
    Q_PROPERTY(bool code READ code NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool rendering READ rendering NOTIFY changed)
    Q_PROPERTY(bool saving READ saving NOTIFY changed)
    Q_PROPERTY(int page READ page NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(QImage image READ image NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QString destination READ destination NOTIFY changed)
    Q_PROPERTY(QStringList printers READ printers NOTIFY changed)
    Q_PROPERTY(bool discovering READ discovering NOTIFY changed)
    Q_PROPERTY(QString printerError READ printerError NOTIFY changed)

public:
    explicit EditorPrint(EditorTabs &tabs);
    ~EditorPrint() override;

    bool hasSelection() const { return end_ > start_; }
    bool code() const { return request_.code; }
    bool ready() const { return active_ && !pdf_.isEmpty() && !rendering_ && !saving_ && !target_.exists; }
    bool rendering() const { return rendering_; }
    bool saving() const { return saving_; }
    int page() const { return page_; }
    int count() const { return count_; }
    QImage image() const { return image_; }
    QString error() const { return error_; }
    QString notice() const { return notice_; }
    QString destination() const { return target_.url.toLocalFile(); }
    QStringList printers() const { return printers_; }
    bool discovering() const { return discovering_; }
    QString printerError() const { return printerError_; }

    Q_INVOKABLE void begin(bool code, const QString &family, int start, int end,
                           QObject *source = nullptr);
    Q_INVOKABLE void configure(const QVariantMap &options);
    Q_INVOKABLE void goTo(int page);
    Q_INVOKABLE void exportPdf(const QUrl &file);
    Q_INVOKABLE void replacePdf(bool confirm);
    Q_INVOKABLE void findPrinters();
    Q_INVOKABLE void print(const QString &printer, int copies);
    Q_INVOKABLE void clear();

signals:
    void changed();
    void confirmOverwrite();
    void printed();

private:
    void invalidate();
    void schedule(int page);
    void render();
    void save(PdfExport::Target target);

    EditorTabs &tabs_;
    PrintLayout::Request request_;
    QString text_, error_, notice_, printerError_;
    QStringList printers_;
    QByteArray pdf_;
    QImage image_;
    PdfExport::Target target_;
    QTimer debounce_;
    QPointer<QObject> source_;
    std::optional<bool> syntaxSelection_;
    QMetaObject::Connection edited_;
    std::shared_ptr<std::atomic_bool> cancel_;
    quint64 session_ = 0;
    int start_ = 0, end_ = 0, page_ = 0, count_ = 0;
    bool markdown_ = false;
    bool active_ = false, rendering_ = false, running_ = false, saving_ = false, discovering_ = false;
};
} // namespace HyprShelld
