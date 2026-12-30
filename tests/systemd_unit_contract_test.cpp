#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QSet>
#include <QStringList>
#include <QtTest>

#include <memory>

namespace {

class IniFile {
public:
    explicit IniFile(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            error_ = QStringLiteral("Cannot open %1: %2")
                         .arg(path, file.errorString());
            return;
        }

        QString section;
        QString continued;
        qsizetype lineNumber = 0;
        while (!file.atEnd()) {
            ++lineNumber;
            auto line = QString::fromUtf8(file.readLine());
            while (line.endsWith(QLatin1Char('\n'))
                   || line.endsWith(QLatin1Char('\r'))) {
                line.chop(1);
            }

            if (!continued.isEmpty()) {
                line = continued + line.trimmed();
                continued.clear();
            }
            if (line.endsWith(QLatin1Char('\\'))) {
                line.chop(1);
                continued = line;
                continue;
            }

            line = line.trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))
                || line.startsWith(QLatin1Char(';'))) {
                continue;
            }

            if (line.startsWith(QLatin1Char('['))
                && line.endsWith(QLatin1Char(']'))) {
                section = line.mid(1, line.size() - 2).trimmed();
                if (section.isEmpty()) {
                    error_ = QStringLiteral("%1:%2: Empty section")
                                 .arg(path)
                                 .arg(lineNumber);
                    return;
                }
                sections_.insert(section);
                continue;
            }

            const auto separator = line.indexOf(QLatin1Char('='));
            if (section.isEmpty() || separator <= 0) {
                error_ = QStringLiteral("%1:%2: Invalid assignment")
                             .arg(path)
                             .arg(lineNumber);
                return;
            }

            const auto key = line.left(separator).trimmed();
            const auto value = line.mid(separator + 1).trimmed();
            assignments_[section][key].append(value);
        }

        if (!continued.isEmpty()) {
            error_ = QStringLiteral("%1: Unterminated continuation").arg(path);
        }
    }

    [[nodiscard]] QString error() const
    {
        return error_;
    }

    [[nodiscard]] bool hasSection(const QString &section) const
    {
        return sections_.contains(section);
    }

    [[nodiscard]] QStringList values(
        const QString &section,
        const QString &key
    ) const
    {
        return assignments_.value(section).value(key);
    }

    [[nodiscard]] QStringList words(
        const QString &section,
        const QString &key
    ) const
    {
        QStringList result;
        for (const auto &value : values(section, key)) {
            result.append(QProcess::splitCommand(value));
        }
        return result;
    }

private:
    QString error_;
    QSet<QString> sections_;
    QHash<QString, QHash<QString, QStringList>> assignments_;
};

QStringList sorted(QStringList values)
{
    values.sort();
    return values;
}

} // namespace

class SystemdUnitContractTest final : public QObject {
    Q_OBJECT

private slots:
    void networkUsageExpiryReadsTheSessionStateDirectory()
    {
        const IniFile unit(QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR)
                           + QStringLiteral("/hyprshelld-network-usage-expire.service"));
        QVERIFY2(unit.error().isEmpty(), qPrintable(unit.error()));
        // A session may import XDG_STATE_HOME after its user manager starts.
        // The recorder and expiry process must both locate the database themselves.
        QVERIFY(unit.values("Unit", "ConditionPathExists").isEmpty());
        const auto args = unit.words("Service", "ExecStart");
        QCOMPARE(args.size(), 2);
        QVERIFY(args.first().endsWith("/hyprshelld-network-usage"));
        QCOMPARE(args.last(), QStringLiteral("--prune"));
    }

    void calendardIsAnOptionalIndependentApplication()
    {
        const IniFile unit(QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR)
                           + QStringLiteral("/hyprshelld-calendard.service"));
        QVERIFY2(unit.error().isEmpty(), qPrintable(unit.error()));
        QCOMPARE(unit.words("Unit", "PartOf"), QStringList{"graphical-session.target"});
        QVERIFY(unit.words("Unit", "Requires").isEmpty());
        QVERIFY(unit.words("Unit", "Wants").isEmpty());
        QVERIFY(!unit.hasSection("Install"));
        QCOMPARE(unit.words("Service", "Slice"), QStringList{"app.slice"});
        QCOMPARE(unit.words("Service", "Type"), QStringList{"dbus"});
        QCOMPARE(unit.words("Service", "BusName"), QStringList{"org.hyprshelld.Calendard1"});
        QCOMPARE(unit.words("Service", "Restart"), QStringList{"no"});
        QCOMPARE(unit.words("Service", "UMask"), QStringList{"0077"});
        QVERIFY(unit.words("Service", "ExecStart").value(0).endsWith("/hyprshelld-calendard"));
        QCOMPARE(unit.words("Service", "ExecStart").value(1), QStringLiteral("--run-service"));
    }

    void notificationsRequireTheRunningShell()
    {
        const IniFile unit(QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR)
                           + QStringLiteral("/hyprshelld-notificationd.service"));
        QVERIFY2(unit.error().isEmpty(), qPrintable(unit.error()));
        QCOMPARE(unit.words("Unit", "PartOf"), QStringList({"hyprshelld.target", "graphical-session.target"}));
        QCOMPARE(unit.words("Unit", "Requisite"), QStringList({"hyprshelld.service", "graphical-session.target"}));
        QCOMPARE(unit.words("Unit", "After"), unit.words("Unit", "Requisite"));
        QVERIFY(unit.words("Unit", "Requires").isEmpty());
        QVERIFY(unit.words("Unit", "Wants").isEmpty());
        QVERIFY(!unit.hasSection("Install"));
        QCOMPARE(unit.words("Service", "Slice"), QStringList{"session-hyprshelld.slice"});
        QCOMPARE(unit.words("Service", "Type"), QStringList{"dbus"});
        QCOMPARE(unit.words("Service", "BusName"), QStringList{"org.hyprshelld.Notifications1"});
        QCOMPARE(unit.words("Service", "Restart"), QStringList{"on-failure"});
        QVERIFY(unit.words("Service", "ExecStart").value(0).endsWith("/hyprshelld-notificationd"));
        QCOMPARE(unit.words("Service", "ExecStart").value(1), QStringLiteral("--shell"));
    }

    void accountsRemainsIndependentOfShellLifetime()
    {
        const IniFile unit(QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR)
                           + QStringLiteral("/hyprshelld-accountsd.service"));
        const IniFile activation(QStringLiteral(HYPRSHELLD_ACCOUNTS1_ACTIVATION_FILE));
        QVERIFY2(unit.error().isEmpty(), qPrintable(unit.error()));
        QVERIFY2(activation.error().isEmpty(), qPrintable(activation.error()));
        QCOMPARE(unit.words("Unit", "PartOf"), QStringList{"graphical-session.target"});
        QCOMPARE(unit.words("Unit", "After"), QStringList{"graphical-session.target"});
        QVERIFY(unit.words("Unit", "Requires").isEmpty());
        QVERIFY(unit.words("Unit", "Wants").isEmpty());
        QVERIFY(!unit.hasSection("Install"));
        QCOMPARE(unit.words("Service", "Slice"), QStringList{"session.slice"});
        QCOMPARE(unit.words("Service", "Type"), QStringList{"dbus"});
        QCOMPARE(unit.words("Service", "BusName"), QStringList{"org.hyprshelld.Accounts1"});
        QCOMPARE(unit.words("Service", "UMask"), QStringList{"0077"});
        QCOMPARE(unit.words("Service", "ExecStart"), QStringList{QStringLiteral(HYPRSHELLD_INSTALL_ACCOUNTSD)});
        QCOMPARE(activation.values("D-BUS Service", "Name"), QStringList{"org.hyprshelld.Accounts1"});
        QCOMPARE(activation.values("D-BUS Service", "SystemdService"), QStringList{"hyprshelld-accountsd.service"});
        QCOMPARE(activation.words("D-BUS Service", "Exec"), QStringList{QStringLiteral(HYPRSHELLD_INSTALL_ACCOUNTSD)});
    }

    void notepaddStartsOnDemand()
    {
        const auto unitRoot = QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR) + QLatin1Char('/');
        const IniFile unit(unitRoot + QStringLiteral("hyprshelld-notepadd.service"));
        QVERIFY2(unit.error().isEmpty(), qPrintable(unit.error()));
        QCOMPARE(unit.words("Unit", "PartOf"), QStringList{"graphical-session.target"});
        QCOMPARE(unit.words("Unit", "After"), QStringList{"graphical-session.target"});
        QVERIFY(unit.words("Unit", "Requires").isEmpty());
        QVERIFY(unit.words("Unit", "Wants").isEmpty());
        QVERIFY(!unit.hasSection("Install"));
        QCOMPARE(unit.words("Service", "Slice"), QStringList{"app.slice"});
        QCOMPARE(unit.words("Service", "Type"), QStringList{"dbus"});
        QCOMPARE(unit.words("Service", "BusName"), QStringList{"org.hyprshelld.Notepadd1"});
        QCOMPARE(unit.words("Service", "UMask"), QStringList{"0077"});
        QCOMPARE(unit.words("Service", "Restart"), QStringList{"no"});
        const auto executable = QFileInfo(QStringLiteral(HYPRSHELLD_INSTALL_EMAIL)).path()
            + QStringLiteral("/hyprshelld-notepadd");
        QCOMPARE(unit.words("Service", "ExecStart"),
                 (QStringList{executable, QStringLiteral("--run-service")}));
    }

    void calculatordStartsOnDemand()
    {
        const auto unitRoot = QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR) + QLatin1Char('/');
        const IniFile unit(unitRoot + QStringLiteral("hyprshelld-calculatord.service"));
        QVERIFY2(unit.error().isEmpty(), qPrintable(unit.error()));
        QCOMPARE(unit.words("Unit", "PartOf"), QStringList{"graphical-session.target"});
        QCOMPARE(unit.words("Unit", "After"), QStringList{"graphical-session.target"});
        QVERIFY(unit.words("Unit", "Requires").isEmpty());
        QVERIFY(unit.words("Unit", "Wants").isEmpty());
        QVERIFY(!unit.hasSection("Install"));
        QCOMPARE(unit.words("Service", "Slice"), QStringList{"app.slice"});
        QCOMPARE(unit.words("Service", "Type"), QStringList{"dbus"});
        QCOMPARE(unit.words("Service", "BusName"), QStringList{"org.hyprshelld.CalculatorApp1"});
        QCOMPARE(unit.words("Service", "UMask"), QStringList{"0077"});
        QCOMPARE(unit.words("Service", "Restart"), QStringList{"no"});
        const auto executable = QFileInfo(QStringLiteral(HYPRSHELLD_INSTALL_EMAIL)).path()
            + QStringLiteral("/hyprshelld-calculatord");
        QCOMPARE(unit.words("Service", "ExecStart"),
                 (QStringList{executable, QStringLiteral("--run-service")}));
    }

    void clockRunsTimersIndependentlyOfItsWindow()
    {
        const auto units = QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR) + QLatin1Char('/');
        const auto executable = QFileInfo(QStringLiteral(HYPRSHELLD_INSTALL_EMAIL)).path()
            + QStringLiteral("/hyprshelld-clock");
        const IniFile app(units + QStringLiteral("hyprshelld-clock.service"));
        const IniFile engine(units + QStringLiteral("hyprshelld-clockd.service"));
        const IniFile activation(QFileInfo(QStringLiteral(HYPRSHELLD_EMAIL1_ACTIVATION_FILE)).path()
            + QStringLiteral("/org.hyprshelld.Clock1.service"));
        for (const auto *unit : {&app, &engine}) {
            QVERIFY2(unit->error().isEmpty(), qPrintable(unit->error()));
            QVERIFY(unit->words("Unit", "Requires").isEmpty());
            QVERIFY(unit->words("Unit", "Wants").isEmpty());
            QVERIFY(!unit->hasSection("Install"));
            QCOMPARE(unit->words("Service", "Type"), QStringList{"dbus"});
            QCOMPARE(unit->words("Service", "UMask"), QStringList{"0077"});
        }
        QCOMPARE(app.words("Unit", "PartOf"), QStringList{"graphical-session.target"});
        QCOMPARE(app.words("Service", "Slice"), QStringList{"app.slice"});
        QCOMPARE(app.words("Service", "BusName"), QStringList{"org.hyprshelld.ClockApp1"});
        QCOMPARE(app.words("Service", "Restart"), QStringList{"no"});
        QCOMPARE(app.words("Service", "ExecStart"),
                 (QStringList{executable, QStringLiteral("--run-service")}));
        QCOMPARE(engine.words("Unit", "PartOf"),
                 QStringList({"hyprshelld.target", "graphical-session.target"}));
        QCOMPARE(engine.words("Unit", "Requisite"),
                 QStringList({"graphical-session.target", "hyprshelld.service"}));
        QCOMPARE(engine.words("Unit", "After"), engine.words("Unit", "Requisite"));
        QCOMPARE(engine.words("Service", "Slice"), QStringList{"session-hyprshelld.slice"});
        QCOMPARE(engine.words("Service", "BusName"), QStringList{"org.hyprshelld.Clock1"});
        QCOMPARE(engine.words("Service", "ExecStart"), QStringList{executable + "d"});
        QCOMPARE(engine.words("Service", "Restart"), QStringList{"on-failure"});
        QCOMPARE(engine.words("Service", "NoNewPrivileges"), QStringList{"yes"});
        QVERIFY2(activation.error().isEmpty(), qPrintable(activation.error()));
        QCOMPARE(activation.values("D-BUS Service", "Name"), engine.words("Service", "BusName"));
        QCOMPARE(activation.values("D-BUS Service", "SystemdService"),
                 QStringList{"hyprshelld-clockd.service"});
        QCOMPARE(activation.words("D-BUS Service", "Exec"), engine.words("Service", "ExecStart"));
    }

    void filesAndItsWorkerStartOnDemand()
    {
        const auto unitRoot = QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR) + QLatin1Char('/');
        const IniFile unit(unitRoot + QStringLiteral("hyprshelld-files.service"));
        QVERIFY2(unit.error().isEmpty(), qPrintable(unit.error()));
        QCOMPARE(unit.words("Unit", "PartOf"), QStringList{"graphical-session.target"});
        QCOMPARE(unit.words("Unit", "After"), QStringList{"graphical-session.target"});
        QVERIFY(unit.words("Unit", "Requires").isEmpty());
        QVERIFY(unit.words("Unit", "Wants").isEmpty());
        QVERIFY(!unit.hasSection("Install"));
        QCOMPARE(unit.words("Service", "Slice"), QStringList{"app.slice"});
        QCOMPARE(unit.words("Service", "Type"), QStringList{"dbus"});
        QCOMPARE(unit.words("Service", "BusName"), QStringList{"org.hyprshelld.FilesApp1"});
        QCOMPARE(unit.words("Service", "UMask"), QStringList{"0077"});
        QCOMPARE(unit.words("Service", "Restart"), QStringList{"no"});
        const auto executable = QFileInfo(QStringLiteral(HYPRSHELLD_INSTALL_EMAIL)).path()
            + QStringLiteral("/hyprshelld-files");
        QCOMPARE(unit.words("Service", "ExecStart"),
                 (QStringList{executable, QStringLiteral("--run-service")}));
        QCOMPARE(unit.words("Service", "ExecStopPost"),
                 (QStringList{executable, QStringLiteral("--lock-secret")}));
        const IniFile worker(unitRoot + QStringLiteral("hyprshelld-filesd.service"));
        QVERIFY2(worker.error().isEmpty(), qPrintable(worker.error()));
        QVERIFY(!worker.hasSection("Install"));
        QCOMPARE(worker.words("Unit", "PartOf"), QStringList{"graphical-session.target"});
        QCOMPARE(worker.words("Service", "BusName"), QStringList{"org.hyprshelld.Files1"});
        QCOMPARE(worker.words("Service", "ExecStart"), QStringList{executable + "d"});
        QCOMPARE(worker.words("Service", "UMask"), QStringList{"0077"});
        QCOMPARE(worker.words("Service", "Restart"), QStringList{"on-failure"});
    }

    void onDemandApplicationsHaveSeparateWindowAndEngineLifetimes_data()
    {
        QTest::addColumn<QString>("appName");
        QTest::addColumn<QString>("busPrefix");
        QTest::newRow("Emaild") << QStringLiteral("email") << QStringLiteral("Email");
        QTest::newRow("Contactsd") << QStringLiteral("contacts") << QStringLiteral("Contacts");
    }

    void onDemandApplicationsHaveSeparateWindowAndEngineLifetimes()
    {
        QFETCH(QString, appName);
        QFETCH(QString, busPrefix);
        const auto unitName = QStringLiteral("hyprshelld-") + appName;
        const auto service = QStringLiteral("org.hyprshelld.") + busPrefix;
        const auto unitRoot = QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR) + QLatin1Char('/');
        const auto executable = QFileInfo(QStringLiteral(HYPRSHELLD_INSTALL_EMAIL)).path()
            + QLatin1Char('/') + unitName;
        const IniFile application(unitRoot + unitName + QStringLiteral(".service"));
        const IniFile engine(unitRoot + unitName + QStringLiteral("d.service"));
        const IniFile activation(
            QFileInfo(QStringLiteral(HYPRSHELLD_EMAIL1_ACTIVATION_FILE)).path()
                + QLatin1Char('/') + service + QStringLiteral("1.service"));
        QVERIFY2(application.error().isEmpty(), qPrintable(application.error()));
        QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
        QVERIFY2(activation.error().isEmpty(), qPrintable(activation.error()));

        for (const auto *unit : {&application, &engine}) {
            QCOMPARE(unit->words("Unit", "PartOf"),
                     QStringList{"graphical-session.target"});
            QCOMPARE(unit->words("Unit", "After"),
                     QStringList{"graphical-session.target"});
            QVERIFY(unit->words("Unit", "Requires").isEmpty());
            QVERIFY(unit->words("Unit", "Wants").isEmpty());
            QVERIFY(!unit->hasSection("Install"));
            QCOMPARE(unit->words("Service", "Slice"), QStringList{"app.slice"});
            QCOMPARE(unit->words("Service", "Type"), QStringList{"dbus"});
            QCOMPARE(unit->words("Service", "UMask"), QStringList{"0077"});
            QCOMPARE(unit->words("Service", "TimeoutStopSec"),
                     QStringList{"15s"});
        }

        QCOMPARE(application.words("Service", "BusName"),
                 QStringList{service + QStringLiteral("App1")});
        QCOMPARE(application.words("Service", "Restart"), QStringList{"no"});
        QCOMPARE(application.words("Service", "ExecStart"),
                 (QStringList{executable, QStringLiteral("--run-service")}));

        QCOMPARE(engine.words("Service", "BusName"),
                 QStringList{service + QStringLiteral("1")});
        QCOMPARE(engine.words("Service", "Restart"),
                 QStringList{"on-failure"});
        QCOMPARE(engine.words("Service", "ExecStart"),
                 QStringList{executable + QLatin1Char('d')});
        QCOMPARE(activation.values("D-BUS Service", "Name"),
                 QStringList{service + QStringLiteral("1")});
        QCOMPARE(activation.values("D-BUS Service", "SystemdService"),
                 QStringList{unitName + QStringLiteral("d.service")});
        QCOMPARE(activation.words("D-BUS Service", "Exec"),
                 QStringList{executable + QLatin1Char('d')});
    }

    void initTestCase()
    {
        const auto unitDirectory = QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR);
        target_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld.target")
        );
        slice_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/session-hyprshelld.slice")
        );
        componentHelpersSlice_ = std::make_unique<IniFile>(
            unitDirectory
                + QStringLiteral("/session-hyprshelld-components.slice")
        );
        coordinator_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld.service")
        );
        configd_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld-configd.service")
        );
        componentd_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld-componentd.service")
        );
        compositord_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld-compositord.service")
        );
        searchd_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld-searchd.service")
        );
        colord_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld-colord.service")
        );
        themed_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld-themed.service")
        );
        bard_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld-bard.service")
        );
        dockd_ = std::make_unique<IniFile>(unitDirectory + QStringLiteral("/hyprshelld-dockd.service"));
        trayd_ = std::make_unique<IniFile>(unitDirectory + QStringLiteral("/hyprshelld-trayd.service"));
        audiod_ = std::make_unique<IniFile>(unitDirectory + QStringLiteral("/hyprshelld-audiod.service"));
        launcherd_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld-launcherd.service")
        );
        surfaced_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld-surfaced.service")
        );

        for (const auto *file : {
                 target_.get(),
                 slice_.get(),
                 componentHelpersSlice_.get(),
                 coordinator_.get(),
                 configd_.get(),
                 componentd_.get(),
                 compositord_.get(),
                 searchd_.get(),
                 colord_.get(),
                 themed_.get(),
                 bard_.get(),
                 launcherd_.get(),
                 dockd_.get(),
                 trayd_.get(),
                 audiod_.get(),
                 surfaced_.get(),
             }) {
            QVERIFY2(file->error().isEmpty(), qPrintable(file->error()));
        }
    }

    void targetOwnsRuntimeServices()
    {
        QCOMPARE(
            sorted(target_->words(QStringLiteral("Unit"), QStringLiteral("Wants"))),
            sorted({
                QStringLiteral("hyprshelld-configd.service"),
                QStringLiteral("hyprshelld-network-usage-expire.timer"),
                QStringLiteral("hyprshelld-weatherd.service"),
                QStringLiteral("hyprshelld-clockd.service"),
                QStringLiteral("hyprshelld-componentd.service"),
                QStringLiteral("hyprshelld-compositord.service"),
                QStringLiteral("hyprshelld-searchd.service"),
                QStringLiteral("hyprshelld-colord.service"),
                QStringLiteral("hyprshelld-themed.service"),
                QStringLiteral("hyprshelld-audiod.service"),
                QStringLiteral("hyprshelld-bard.service"),
                QStringLiteral("hyprshelld-launcherd.service"),
                QStringLiteral("hyprshelld-notificationd.service"),
                QStringLiteral("hyprshelld-surfaced.service"),
            })
        );
        QCOMPARE(
            sorted(target_->words(QStringLiteral("Unit"), QStringLiteral("After"))),
            sorted({"graphical-session.target", "hyprshelld.service"})
        );
        QCOMPARE(
            target_->words(QStringLiteral("Unit"), QStringLiteral("PartOf")),
            QStringList{QStringLiteral("graphical-session.target")}
        );
        QCOMPARE(target_->words("Unit", "Requisite"), QStringList{"graphical-session.target"});
        QVERIFY(target_->values("Install", "WantedBy").isEmpty());

        QVERIFY(target_->values(QStringLiteral("Unit"), QStringLiteral("Requires")).isEmpty());
        QCOMPARE(target_->words("Unit", "BindsTo"), QStringList{"hyprshelld.service"});
        QVERIFY(target_->values(QStringLiteral("Unit"), QStringLiteral("Upholds")).isEmpty());
        QVERIFY(!target_->words(QStringLiteral("Unit"), QStringLiteral("Wants"))
                     .contains(QStringLiteral("hyprshelld-settings.service")));
    }

    void coordinatorDefinesTheShellLifetime()
    {
        QCOMPARE(sorted(coordinator_->words("Unit", "Wants")),
                 sorted({"hyprshelld.target", "hyprshelld-auth-agent.service"}));
        QCOMPARE(sorted(coordinator_->words("Unit", "PartOf")),
                 sorted({"graphical-session.target", "hyprshelld.target"}));
        QCOMPARE(coordinator_->words("Unit", "Requisite"), QStringList{"graphical-session.target"});
        QCOMPARE(coordinator_->words("Unit", "After"), QStringList{"graphical-session.target"});
        QCOMPARE(coordinator_->words("Service", "ExecStartPre"),
                 QStringList{QStringLiteral(HYPRSHELLD_INSTALL_SESSION_VERIFY)});
        QCOMPARE(coordinator_->words("Service", "Restart"), QStringList{"on-failure"});
        QCOMPARE(coordinator_->words("Service", "RestartMode"), QStringList{"direct"});
        QCOMPARE(coordinator_->words("Service", "RestartSec"), QStringList{"1s"});
        QCOMPARE(coordinator_->words("Unit", "StartLimitBurst"), QStringList{"5"});
        QCOMPARE(coordinator_->words("Unit", "StartLimitIntervalSec"), QStringList{"60s"});
        QVERIFY(!coordinator_->hasSection("Install"));
    }

    void authenticationCheckFollowsVerifiedStartupWithoutBlockingIt()
    {
        IniFile agent(QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR) + "/hyprshelld-auth-agent.service");
        QVERIFY2(agent.error().isEmpty(), qPrintable(agent.error()));
        const auto parents = sorted({"graphical-session.target", "hyprshelld.service"});
        QCOMPARE(sorted(agent.words("Unit", "Requisite")), parents);
        QCOMPARE(sorted(agent.words("Unit", "After")), parents);
        QCOMPARE(agent.words("Unit", "PartOf"), QStringList{"hyprshelld.service"});
        QCOMPARE(agent.words("Service", "Type"), QStringList{"oneshot"});
        QCOMPARE(agent.words("Service", "ExecStart"),
                 QStringList({QStringLiteral(HYPRSHELLD_INSTALL_AUTH_AGENT), "--ensure"}));
        QVERIFY(agent.values("Service", "ExecStop").isEmpty());
        QVERIFY(!agent.hasSection("Install"));
    }

    void wallpaperIsConditionalAndFollowsShellLifetime()
    {
        IniFile paper(QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR)
                      + QStringLiteral("/hyprshelld-hyprpaper.service"));
        QVERIFY2(paper.error().isEmpty(), qPrintable(paper.error()));
        QCOMPARE(paper.words("Unit", "Requisite"), QStringList{"hyprshelld.target"});
        QCOMPARE(sorted(paper.words("Unit", "PartOf")),
                 sorted({"hyprshelld.target", "graphical-session.target"}));
        QVERIFY(!paper.words("Unit", "PartOf").contains("hyprshelld.service"));
        QVERIFY(paper.words("Unit", "Requires").isEmpty());
        QVERIFY(!paper.hasSection("Install"));
        QVERIFY(!target_->words("Unit", "Wants").contains("hyprshelld-hyprpaper.service"));
        const auto guard = paper.words("Service", "ExecStartPre");
        QCOMPARE(guard, (QStringList{QFileInfo(QStringLiteral(HYPRSHELLD_INSTALL_COORDINATOR)).absolutePath()
            + "/hyprshelld-wallpaper-image", "--check-start"}));
        QCOMPARE(paper.words("Service", "ExecStartPost"), (QStringList{guard[0], "--pin-socket"}));
        QCOMPARE(paper.words("Service", "ExecStopPost"), (QStringList{guard[0], "--release-socket"}));
        QCOMPARE(paper.values("Service", "Restart"), QStringList{"on-failure"});
        const auto command = paper.words("Service", "ExecStart");
        QCOMPARE(command.size(), 3);
        QCOMPARE(QFileInfo(command[0]).fileName(), QStringLiteral("hyprpaper"));
        QCOMPARE(command[1], QStringLiteral("-c"));
        QVERIFY(command[2].endsWith("/hyprshelld/wallpaper/hyprpaper.conf"));
    }

    void idleIsExplicitAndStopsWithShell()
    {
        IniFile idle(QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR) + "/hyprshelld-hypridle.service");
        QVERIFY2(idle.error().isEmpty(), qPrintable(idle.error()));
        QCOMPARE(idle.words("Unit", "PartOf"), (QStringList{"hyprshelld.target", "graphical-session.target"}));
        QCOMPARE(idle.words("Unit", "Requisite"), QStringList{"hyprshelld.target"});
        QVERIFY(!idle.hasSection("Install"));
        QVERIFY(!target_->words("Unit", "Wants").contains("hyprshelld-hypridle.service"));
        const auto command = idle.words("Service", "ExecStart");
        QCOMPARE(command.size(), 2);
        QCOMPARE(QFileInfo(command[0]).fileName(), QStringLiteral("hyprshelld-idle"));
        QCOMPARE(command[1], QStringLiteral("--run"));
        QVERIFY(!idle.words("Unit", "PartOf").contains("hyprshelld-lock.service"));
    }

    void lockIsManualAndIndependentOfShellStop()
    {
        IniFile lock(QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR) + "/hyprshelld-lock.service");
        QVERIFY2(lock.error().isEmpty(), qPrintable(lock.error()));
        QCOMPARE(lock.words("Unit", "PartOf"), QStringList{"graphical-session.target"});
        QVERIFY(lock.words("Unit", "Requisite").isEmpty());
        QVERIFY(lock.words("Unit", "Requires").isEmpty());
        QVERIFY(lock.words("Unit", "BindsTo").isEmpty());
        const QString observer = QStringLiteral("hyprshelld-lock-hint.service");
        QVERIFY(lock.words("Unit", "Upholds").contains(observer));
        QVERIFY(!lock.words("Unit", "After").contains(observer));
        IniFile hint(QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR) + "/" + observer);
        QVERIFY2(hint.error().isEmpty(), qPrintable(hint.error()));
        QCOMPARE(hint.words("Unit", "PartOf"), QStringList{"graphical-session.target"});
        QVERIFY(hint.words("Unit", "BindsTo").isEmpty());
        QVERIFY(hint.words("Unit", "Requires").isEmpty());
        QVERIFY(!hint.words("Unit", "Before").contains("hyprshelld-lock.service"));
        QVERIFY(hint.words("Service", "ExecStart").value(0).endsWith("/hyprshelld-lock-hint"));
        QVERIFY(!hint.hasSection("Install"));
        QVERIFY(!lock.hasSection("Install"));
        QVERIFY(!target_->words("Unit", "Wants").contains("hyprshelld-lock.service"));
        QCOMPARE(lock.values("Service", "Restart"), QStringList{"no"});
        QCOMPARE(lock.values("Service", "Slice"), QStringList{"session.slice"});
        const auto command = lock.words("Service", "ExecStart");
        QCOMPARE(command.size(), 2);
        QCOMPARE(QFileInfo(command[0]).fileName(), QStringLiteral("hyprshelld-lock"));
        QCOMPARE(command[1], QStringLiteral("--run"));
    }

    void servicesUseBoundedSystemdRecovery()
    {
        for (const auto *service : {
                 configd_.get(),
                 componentd_.get(),
                 compositord_.get(),
                 searchd_.get(),
                 colord_.get(),
                 themed_.get(),
                 bard_.get(),
                 launcherd_.get(),
                 dockd_.get(),
                 trayd_.get(),
                 audiod_.get(),
                 surfaced_.get(),
             }) {
            const bool quickshellService = service == bard_.get() || service == launcherd_.get()
                || service == dockd_.get() || service == surfaced_.get();
            QCOMPARE(
                sorted(service->words(QStringLiteral("Unit"), QStringLiteral("PartOf"))),
                sorted({
                    QStringLiteral("graphical-session.target"),
                    QStringLiteral("hyprshelld.target"),
                })
            );
            QStringList expectedAfter{"graphical-session.target", "hyprshelld.service"};
            QStringList expectedWants;
            if (service == componentd_.get()) {
                // Keep the helpers' cgroup available between consecutive inspections.
                expectedWants.append(QStringLiteral("session-hyprshelld-components.slice"));
                expectedAfter.append(expectedWants);
            }
            QCOMPARE(sorted(service->words("Unit", "After")), sorted(expectedAfter));
            QCOMPARE(service->words("Unit", "Wants"), expectedWants);
            QCOMPARE(
                service->values(
                    QStringLiteral("Unit"),
                    QStringLiteral("StartLimitIntervalSec")
                ),
                QStringList{QStringLiteral("30s")}
            );
            QCOMPARE(
                service->values(
                    QStringLiteral("Unit"),
                    QStringLiteral("StartLimitBurst")
                ),
                QStringList{quickshellService
                    ? QStringLiteral("10") : QStringLiteral("5")}
            );
            QCOMPARE(
                service->values(QStringLiteral("Service"), QStringLiteral("Slice")),
                QStringList{QStringLiteral("session-hyprshelld.slice")}
            );
            QCOMPARE(
                service->values(QStringLiteral("Service"), QStringLiteral("Restart")),
                QStringList{service == trayd_.get() ? QStringLiteral("on-failure") : QStringLiteral("always")}
            );
            QCOMPARE(
                service->values(
                    QStringLiteral("Service"),
                    QStringLiteral("RestartMode")
                ),
                QStringList{QStringLiteral("direct")}
            );
            QCOMPARE(
                service->values(
                    QStringLiteral("Service"),
                    QStringLiteral("RestartSec")
                ),
                QStringList{quickshellService
                    ? QStringLiteral("2s") : QStringLiteral("1s")}
            );
            QCOMPARE(
                service->values(
                    QStringLiteral("Service"),
                    QStringLiteral("TimeoutStopSec")
                ),
                QStringList{QStringLiteral("5s")}
            );
            QVERIFY(!service->hasSection(QStringLiteral("Install")));
            QCOMPARE(sorted(service->words("Unit", "Requisite")),
                     sorted({"graphical-session.target", "hyprshelld.service"}));
            for (const auto *relation : {"Requires", "BindsTo", "Upholds"})
                QVERIFY2(service->values("Unit", QString::fromLatin1(relation)).isEmpty(), relation);
        }

        // The bar retries long enough for the component plan to quarantine
        // an unhealthy declarative component before its start budget runs out.
        constexpr auto activationDeadlineSeconds = 8;
        constexpr auto bardRestartSeconds = 2;
        constexpr auto bardStartLimitBurst = 10;
        const auto startsThroughSafePlan =
            activationDeadlineSeconds / bardRestartSeconds + 2;
        QVERIFY(startsThroughSafePlan < bardStartLimitBurst);

        QCOMPARE(
            slice_->values(
                QStringLiteral("Unit"),
                QStringLiteral("StopWhenUnneeded")
            ),
            QStringList{QStringLiteral("yes")}
        );
        QCOMPARE(
            componentHelpersSlice_->values(
                QStringLiteral("Unit"),
                QStringLiteral("StopWhenUnneeded")
            ),
            QStringList{QStringLiteral("yes")}
        );
        QCOMPARE(
            componentHelpersSlice_->values(
                QStringLiteral("Slice"),
                QStringLiteral("MemoryMax")
            ),
            QStringList{QStringLiteral("512M")}
        );
        QCOMPARE(
            componentHelpersSlice_->values(
                QStringLiteral("Slice"),
                QStringLiteral("MemorySwapMax")
            ),
            QStringList{QStringLiteral("0")}
        );
        QCOMPARE(
            componentHelpersSlice_->values(
                QStringLiteral("Slice"),
                QStringLiteral("TasksMax")
            ),
            QStringList{QStringLiteral("32")}
        );
    }

    void serviceTypesAndCommandsMatchProcesses()
    {
        QCOMPARE(
            coordinator_->values(QStringLiteral("Service"), QStringLiteral("Type")),
            QStringList{QStringLiteral("notify")}
        );
        QVERIFY(coordinator_->values("Service", "BusName").isEmpty());
        QCOMPARE(
            coordinator_->words(QStringLiteral("Service"), QStringLiteral("ExecStart")),
            QStringList{QStringLiteral(HYPRSHELLD_INSTALL_COORDINATOR)}
        );

        QCOMPARE(
            configd_->values(QStringLiteral("Service"), QStringLiteral("Type")),
            QStringList{QStringLiteral("dbus")}
        );
        QCOMPARE(
            configd_->values(QStringLiteral("Service"), QStringLiteral("BusName")),
            QStringList{QStringLiteral("org.hyprshelld.Config1")}
        );
        QCOMPARE(
            configd_->words(QStringLiteral("Service"), QStringLiteral("ExecStart")),
            QStringList{QStringLiteral(HYPRSHELLD_INSTALL_CONFIGD)}
        );

        QCOMPARE(
            componentd_->values(QStringLiteral("Service"), QStringLiteral("Type")),
            QStringList{QStringLiteral("dbus")}
        );
        QCOMPARE(
            componentd_->values(QStringLiteral("Service"), QStringLiteral("BusName")),
            QStringList{QStringLiteral("org.hyprshelld.ComponentManager1")}
        );
        QCOMPARE(
            componentd_->words(QStringLiteral("Service"), QStringLiteral("ExecStart")),
            QStringList{QStringLiteral(HYPRSHELLD_INSTALL_COMPONENTD)}
        );

        QCOMPARE(
            compositord_->values(QStringLiteral("Service"), QStringLiteral("Type")),
            QStringList{QStringLiteral("dbus")}
        );
        QCOMPARE(
            compositord_->values(QStringLiteral("Service"), QStringLiteral("BusName")),
            QStringList{QStringLiteral("org.hyprshelld.Compositor1")}
        );
        QCOMPARE(
            compositord_->words(QStringLiteral("Service"), QStringLiteral("ExecStart")),
            QStringList{QStringLiteral(HYPRSHELLD_INSTALL_COMPOSITORD)}
        );
        QCOMPARE(
            compositord_->values(QStringLiteral("Service"), QStringLiteral("UMask")),
            QStringList{QStringLiteral("0077")}
        );

        QCOMPARE(
            searchd_->values(QStringLiteral("Service"), QStringLiteral("Type")),
            QStringList{QStringLiteral("dbus")}
        );
        QCOMPARE(
            searchd_->values(QStringLiteral("Service"), QStringLiteral("BusName")),
            QStringList{QStringLiteral("org.hyprshelld.Search1")}
        );
        QCOMPARE(
            searchd_->words(QStringLiteral("Service"), QStringLiteral("ExecStart")),
            QStringList{QStringLiteral(HYPRSHELLD_INSTALL_SEARCHD)}
        );

        QCOMPARE(
            colord_->values(QStringLiteral("Service"), QStringLiteral("Type")),
            QStringList{QStringLiteral("dbus")}
        );
        QCOMPARE(
            colord_->values(QStringLiteral("Service"), QStringLiteral("BusName")),
            QStringList{QStringLiteral("org.hyprshelld.Color1")}
        );
        QCOMPARE(
            colord_->words(QStringLiteral("Service"), QStringLiteral("ExecStart")),
            QStringList{QStringLiteral(HYPRSHELLD_INSTALL_COLORD)}
        );
        QCOMPARE(
            themed_->values(QStringLiteral("Service"), QStringLiteral("Type")),
            QStringList{QStringLiteral("dbus")}
        );
        QCOMPARE(
            themed_->values(QStringLiteral("Service"), QStringLiteral("BusName")),
            QStringList{QStringLiteral("org.hyprshelld.Theme1")}
        );
        QCOMPARE(
            themed_->words(QStringLiteral("Service"), QStringLiteral("ExecStart")),
            QStringList{QStringLiteral(HYPRSHELLD_INSTALL_THEMED)}
        );

        QCOMPARE(bard_->values("Service", "Type"), QStringList{"exec"});
        QVERIFY(bard_->values("Service", "BusName").isEmpty());
        QCOMPARE(bard_->words("Service", "ExecStart"),
                 (QStringList{QStringLiteral(HYPRSHELLD_QUICKSHELL_EXECUTABLE),
                              QStringLiteral("--path"), QStringLiteral(HYPRSHELLD_INSTALL_BARD)}));
        QCOMPARE(sorted(bard_->words("Service", "Environment")), sorted({
            QStringLiteral("QML_IMPORT_PATH=") + QStringLiteral(HYPRSHELLD_INSTALL_QML),
            QStringLiteral("HYPRSHELLD_QUICKSHELL_EXECUTABLE=") + QStringLiteral(HYPRSHELLD_QUICKSHELL_EXECUTABLE),
            QStringLiteral("QS_DISABLE_CRASH_HANDLER=1"),
        }));

        for (const auto *service : {launcherd_.get(), dockd_.get(), surfaced_.get()}) {
            QCOMPARE(service->values("Service", "Type"), QStringList{"exec"});
            QVERIFY(service->values("Service", "BusName").isEmpty());
            const auto profile = service == launcherd_.get()
                ? QStringLiteral(HYPRSHELLD_INSTALL_LAUNCHERD)
                : service == dockd_.get() ? QStringLiteral(HYPRSHELLD_INSTALL_DOCKD)
                                         : QStringLiteral(HYPRSHELLD_INSTALL_SURFACED);
            QCOMPARE(service->words("Service", "ExecStart"), (QStringList{
                QStringLiteral(HYPRSHELLD_QUICKSHELL_EXECUTABLE),
                QStringLiteral("--path"), profile,
            }));
            QCOMPARE(sorted(service->words("Service", "Environment")), sorted({
                QStringLiteral("QML_IMPORT_PATH=") + QStringLiteral(HYPRSHELLD_INSTALL_QML),
                QStringLiteral("QS_DISABLE_CRASH_HANDLER=1"),
            }));
        }
    }

    void trayRunsOnlyOnDemand()
    {
        QVERIFY(!target_->words("Unit", "Wants").contains("hyprshelld-trayd.service"));
        QCOMPARE(trayd_->words("Service", "Type"), QStringList{"dbus"});
        QCOMPARE(trayd_->words("Service", "BusName"), QStringList{"org.hyprshelld.Tray1"});
        QCOMPARE(trayd_->words("Service", "ExecStart"), QStringList{QStringLiteral(HYPRSHELLD_INSTALL_TRAYD)});
        QCOMPARE(trayd_->words("Service", "UMask"), QStringList{"0077"});
    }

    void audioFollowsShellLifetime()
    {
        QVERIFY(target_->words("Unit", "Wants").contains("hyprshelld-audiod.service"));
        QCOMPARE(audiod_->words("Service", "Type"), QStringList{"dbus"});
        QCOMPARE(audiod_->words("Service", "BusName"), QStringList{"org.hyprshelld.Audio1"});
        QCOMPARE(audiod_->words("Service", "ExecStart"), QStringList{QStringLiteral(HYPRSHELLD_INSTALL_AUDIOD)});
        QCOMPARE(audiod_->words("Service", "UMask"), QStringList{"0077"});
    }

    void restrictedBackendsOnlyUseUnixSockets()
    {
        for (const auto *service : {colord_.get(), themed_.get(), trayd_.get(), audiod_.get()}) {
            QCOMPARE(service->values("Service", "NoNewPrivileges"), QStringList{"yes"});
            QCOMPARE(service->values("Service", "SystemCallArchitectures"), QStringList{"native"});
            QCOMPARE(service->words("Service", "RestrictAddressFamilies"), QStringList{"AF_UNIX"});
        }
    }

private:
    std::unique_ptr<IniFile> target_;
    std::unique_ptr<IniFile> slice_;
    std::unique_ptr<IniFile> componentHelpersSlice_;
    std::unique_ptr<IniFile> coordinator_;
    std::unique_ptr<IniFile> configd_;
    std::unique_ptr<IniFile> componentd_;
    std::unique_ptr<IniFile> compositord_;
    std::unique_ptr<IniFile> searchd_;
    std::unique_ptr<IniFile> colord_;
    std::unique_ptr<IniFile> themed_;
    std::unique_ptr<IniFile> bard_;
    std::unique_ptr<IniFile> dockd_;
    std::unique_ptr<IniFile> trayd_;
    std::unique_ptr<IniFile> audiod_;
    std::unique_ptr<IniFile> launcherd_;
    std::unique_ptr<IniFile> surfaced_;
};

QTEST_GUILESS_MAIN(SystemdUnitContractTest)

#include "systemd_unit_contract_test.moc"
