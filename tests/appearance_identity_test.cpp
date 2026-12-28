#include "appearance_identity.h"
#include "launcher_models.h"
#include "search_result_model.h"

#include <QDir>
#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QItemSelectionModel>
#include <QPersistentModelIndex>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

// These unit fixtures stand in for the models' ordinary friend controllers.
// The target compiles the real models, not their service-facing controllers.
namespace HyprShelld {
class LauncherControllerPrivate {
public:
    static void seed(LauncherResultModel &model) {
        LauncherResultItem item;
        item.desktopId = QStringLiteral("fixture.desktop");
        item.name = QStringLiteral("Fixture");
        item.iconName = QStringLiteral("fixture-app");
        model.replace({item});
    }
    static void seed(LauncherActionModel &model) {
        model.replace({{QStringLiteral("fixture-action"), QStringLiteral("Fixture action"), QStringLiteral("fixture-app")}});
    }
};
class SearchdControllerPrivate {
public:
    static void seed(SearchResultModel &model) {
        SearchResultItem item;
        item.resultId = QStringLiteral("opaque-result");
        item.resultKind = QStringLiteral("application");
        item.title = QStringLiteral("Fixture result");
        item.iconName = QStringLiteral("fixture-app");
        model.replace({item});
    }
};
}

class AppearanceIdentityTest final : public QObject {
    Q_OBJECT
private slots:
    void init()
    {
        oldPaths_ = QIcon::themeSearchPaths();
        oldTheme_ = QIcon::themeName();
        oldFallback_ = QIcon::fallbackThemeName();
        oldFont_ = QGuiApplication::font();
        temporary_ = std::make_unique<QTemporaryDir>();
        QVERIFY(temporary_->isValid());
        for (const auto &name : {QStringLiteral("fixture-red"), QStringLiteral("fixture-blue")}) {
            const auto root = temporary_->path() + u'/' + name;
            QVERIFY(QDir().mkpath(root + QStringLiteral("/48x48/apps")));
            QFile index(root + QStringLiteral("/index.theme"));
            QVERIFY(index.open(QIODevice::WriteOnly));
            const QByteArray contents = "[Icon Theme]\nName=Fixture\nDirectories=48x48/apps\n\n[48x48/apps]\nSize=48\nType=Fixed\nContext=Applications\n";
            QCOMPARE(index.write(contents), contents.size());
            index.close();
            QImage image(48, 48, QImage::Format_ARGB32);
            image.fill(name == u"fixture-red" ? Qt::red : Qt::blue);
            QVERIFY(image.save(root + QStringLiteral("/48x48/apps/fixture-app.png")));
            QVERIFY(image.save(root + QStringLiteral("/48x48/apps/view-grid-symbolic.png")));
        }
        QIcon::setThemeSearchPaths({temporary_->path()});
        QIcon::setFallbackThemeName(QStringLiteral("fixture-red"));
        QIcon::setThemeName(QStringLiteral("fixture-red"));
    }
    void cleanup()
    {
        QGuiApplication::setFont(oldFont_);
        QIcon::setThemeSearchPaths(oldPaths_);
        QIcon::setFallbackThemeName(oldFallback_);
        QIcon::setThemeName(oldTheme_);
        temporary_.reset();
    }
    void launcherIconsInvalidateWithoutReplacingRows()
    {
        HyprShelld::LauncherResultModel model;
        HyprShelld::LauncherControllerPrivate::seed(model);
        verifyThemeChange(model, HyprShelld::LauncherResultModel::IconSourceRole,
            HyprShelld::LauncherResultModel::DesktopIdRole, QStringLiteral("fixture.desktop"));
    }
    void actionIconsInvalidateWithoutReplacingRows()
    {
        HyprShelld::LauncherActionModel model;
        HyprShelld::LauncherControllerPrivate::seed(model);
        verifyThemeChange(model, HyprShelld::LauncherActionModel::IconSourceRole,
            HyprShelld::LauncherActionModel::ActionIdRole, QStringLiteral("fixture-action"));
    }
    void categoryIconsInvalidateWithoutReplacingRows()
    {
        HyprShelld::LauncherCategoryModel model;
        verifyThemeChange(model, HyprShelld::LauncherCategoryModel::IconSourceRole,
            HyprShelld::LauncherCategoryModel::CategoryIdRole, QStringLiteral("all"));
    }
    void searchIconsInvalidateWithoutReplacingRows()
    {
        HyprShelld::SearchResultModel model;
        HyprShelld::SearchdControllerPrivate::seed(model);
        verifyThemeChange(model, HyprShelld::SearchResultModel::IconSourceRole,
            HyprShelld::SearchResultModel::ResultIdRole, QStringLiteral("opaque-result"));
    }
    void previewDoesNotApplyTypography()
    {
        HyprShelld::AppearanceIdentity identity;
        const auto font = QGuiApplication::font();
        const auto theme = QIcon::themeName();
        QSignalSpy changes(&identity, &HyprShelld::AppearanceIdentity::changed);
        QCOMPARE(identity.previewFont(QString()), font.family());
        for (const auto &choice : identity.iconChoices()) {
            const auto name = choice.toMap().value(QStringLiteral("value")).toString();
            if (name.isEmpty())
                continue;
            QCOMPARE(identity.previewTheme(name), name);
            const auto icon = identity.previewIcon(name, QStringLiteral("folder"));
            QVERIFY(icon.isEmpty() || icon.isLocalFile());
            QVERIFY(identity.previewIcon(name, QStringLiteral("../folder")).isEmpty());
        }
        QCOMPARE(QGuiApplication::font(), font);
        QCOMPARE(QIcon::themeName(), theme);
        QCOMPARE(changes.size(), 0);
    }
    void identityPublishesThemeEventAndKeepsMissingChoice()
    {
        HyprShelld::AppearanceIdentity identity;
        HyprShelld::LauncherResultModel model;
        HyprShelld::LauncherControllerPrivate::seed(model);
        QIcon::setThemeName(QStringLiteral("fixture-blue"));
        QCOMPARE(pixel(model.data(model.index(0), HyprShelld::LauncherResultModel::IconSourceRole)), QColor(Qt::blue));
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        identity.setIconTheme(QStringLiteral("missing-system-theme-fixture"));
        QVERIFY(!identity.iconsAvailable());
        QCOMPARE(identity.iconTheme(), QStringLiteral("missing-system-theme-fixture"));
        QCOMPARE(identity.effectiveIconTheme(), QStringLiteral("fixture-red"));
        QCOMPARE(QIcon::themeName(), QStringLiteral("fixture-red"));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(pixel(model.data(model.index(0), HyprShelld::LauncherResultModel::IconSourceRole)), QColor(Qt::red));
        identity.setIconTheme(QString{});
        QVERIFY(identity.iconsAvailable());
        QCOMPARE(identity.effectiveIconTheme(), QStringLiteral("fixture-red"));
    }
    void missingFontFallsBackWithoutErasingChoice()
    {
        HyprShelld::AppearanceIdentity identity;
        const auto baseline = QGuiApplication::font();
        identity.setFontFamily(QStringLiteral("Missing HSD font fixture 923840"));
        QVERIFY(!identity.fontAvailable());
        QCOMPARE(identity.fontFamily(), QStringLiteral("Missing HSD font fixture 923840"));
        QCOMPARE(identity.effectiveFontFamily(), baseline.family());
        QCOMPARE(QGuiApplication::font().family(), baseline.family());
        identity.setFontFamily(QString{});
        QVERIFY(identity.fontAvailable());
        QCOMPARE(QGuiApplication::font(), baseline);
    }
    void systemFontSelectionUpdatesApplicationFont()
    {
        HyprShelld::AppearanceIdentity identity;
        const auto baseline = QGuiApplication::font();
        const auto choices = identity.fontChoices();
        QVERIFY2(choices.size() > 1, "At least one system font is required for the native UI test environment");
        const auto selected = choices[1].toMap().value(QStringLiteral("value")).toString();
        identity.setFontFamily(selected);
        QVERIFY(identity.fontAvailable());
        QCOMPARE(QGuiApplication::font().family(), selected);
        identity.setFontFamily(QString{});
        QCOMPARE(QGuiApplication::font(), baseline);
    }
    void emptyModelsThemeChangeIsSilent()
    {
        HyprShelld::LauncherResultModel launcher;
        HyprShelld::LauncherActionModel actions;
        HyprShelld::SearchResultModel search;
        QSignalSpy a(&launcher, &QAbstractItemModel::dataChanged);
        QSignalSpy b(&actions, &QAbstractItemModel::dataChanged);
        QSignalSpy c(&search, &QAbstractItemModel::dataChanged);
        QEvent event(QEvent::ThemeChange);
        QCoreApplication::sendEvent(qApp, &event);
        QVERIFY(a.isEmpty()); QVERIFY(b.isEmpty()); QVERIFY(c.isEmpty());
    }
    void neutralPreviewDoesNotMutateDesktopIdentity()
    {
        HyprShelld::AppearanceIdentity identity;
        const auto font = QGuiApplication::font();
        const auto theme = QIcon::themeName();
        QSignalSpy changed(&identity, &HyprShelld::AppearanceIdentity::changed);
        const auto first = identity.neutralAvatarSource(Qt::cyan, Qt::black);
        QVERIFY(first.toString().startsWith(QStringLiteral("data:image/png;base64,")));
        QVERIFY(first != identity.neutralAvatarSource(Qt::magenta, Qt::white));
        QCOMPARE(QGuiApplication::font(), font);
        QCOMPARE(QIcon::themeName(), theme);
        QVERIFY(changed.isEmpty());
    }
private:
    QColor pixel(const QVariant &source)
    {
        const auto text = source.toString();
        const auto bytes = QByteArray::fromBase64(text.sliced(text.indexOf(u',') + 1).toLatin1());
        const auto image = QImage::fromData(bytes, "PNG");
        return image.isNull() ? QColor{} : image.pixelColor(image.width() / 2, image.height() / 2);
    }
    void verifyThemeChange(QAbstractItemModel &model, int iconRole, int identityRole, const QString &id)
    {
        QPersistentModelIndex row(model.index(0, 0));
        QItemSelectionModel selection(&model);
        selection.setCurrentIndex(row, QItemSelectionModel::ClearAndSelect);
        QCOMPARE(pixel(model.data(row, iconRole)), QColor(Qt::red));
        const auto count = model.rowCount();
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        QSignalSpy selectionChanged(&selection, &QItemSelectionModel::currentChanged);
        QIcon::setThemeName(QStringLiteral("fixture-blue"));
        QEvent event(QEvent::ThemeChange);
        QCoreApplication::sendEvent(qApp, &event);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(changed[0][2].value<QList<int>>(), QList<int>{iconRole});
        QCOMPARE(pixel(model.data(row, iconRole)), QColor(Qt::blue));
        QCOMPARE(model.rowCount(), count);
        QCOMPARE(model.data(row, identityRole).toString(), id);
        QVERIFY(row.isValid());
        QCOMPARE(selection.currentIndex(), QModelIndex(row));
        QVERIFY(selection.isSelected(row));
        QVERIFY(selectionChanged.isEmpty());
        QVERIFY(reset.isEmpty());
    }
    std::unique_ptr<QTemporaryDir> temporary_;
    QStringList oldPaths_;
    QString oldTheme_;
    QString oldFallback_;
    QFont oldFont_;
};

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    AppearanceIdentityTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "appearance_identity_test.moc"
