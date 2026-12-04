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

    void emaildHasSeparateOptionalApplicationAndEngineLifetimes()
    {
        const IniFile application(QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR)
                                  + QStringLiteral("/hyprshelld-email.service"));
        const IniFile engine(QStringLiteral(HYPRSHELLD_SYSTEMD_UNIT_DIR)
                             + QStringLiteral("/hyprshelld-emaild.service"));
        const IniFile activation(QStringLiteral(HYPRSHELLD_EMAIL1_ACTIVATION_FILE));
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
                 QStringList{"org.hyprshelld.EmailApp1"});
        QCOMPARE(application.words("Service", "Restart"), QStringList{"no"});
        QCOMPARE(application.words("Service", "ExecStart"),
                 (QStringList{QStringLiteral(HYPRSHELLD_INSTALL_EMAIL),
                              QStringLiteral("--run-service")}));

        QCOMPARE(engine.words("Service", "BusName"),
                 QStringList{"org.hyprshelld.Email1"});
        QCOMPARE(engine.words("Service", "Restart"),
                 QStringList{"on-failure"});
        QCOMPARE(engine.words("Service", "ExecStart"),
                 QStringList{QStringLiteral(HYPRSHELLD_INSTALL_EMAILD)});
        QCOMPARE(activation.values("D-BUS Service", "Name"),
                 QStringList{"org.hyprshelld.Email1"});
        QCOMPARE(activation.values("D-BUS Service", "SystemdService"),
                 QStringList{"hyprshelld-emaild.service"});
        QCOMPARE(activation.words("D-BUS Service", "Exec"),
                 QStringList{QStringLiteral(HYPRSHELLD_INSTALL_EMAILD)});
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
        surfaced_ = std::make_unique<IniFile>(
            unitDirectory + QStringLiteral("/hyprshelld-surfaced.service")
        );
        activation_ = std::make_unique<IniFile>(
            QStringLiteral(HYPRSHELLD_CONFIG1_ACTIVATION_FILE)
        );
        componentActivation_ = std::make_unique<IniFile>(
            QStringLiteral(HYPRSHELLD_COMPONENT_MANAGER1_ACTIVATION_FILE)
        );
        compositorActivation_ = std::make_unique<IniFile>(
            QStringLiteral(HYPRSHELLD_COMPOSITOR1_ACTIVATION_FILE)
        );
        searchActivation_ = std::make_unique<IniFile>(
            QStringLiteral(HYPRSHELLD_SEARCH1_ACTIVATION_FILE)
        );
        colorActivation_ = std::make_unique<IniFile>(
            QStringLiteral(HYPRSHELLD_COLOR1_ACTIVATION_FILE)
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
                 surfaced_.get(),
                 activation_.get(),
                 componentActivation_.get(),
                 compositorActivation_.get(),
                 searchActivation_.get(),
                 colorActivation_.get(),
             }) {
            QVERIFY2(file->error().isEmpty(), qPrintable(file->error()));
        }
    }

    void targetOwnsRuntimeServices()
    {
        QCOMPARE(
            sorted(target_->words(QStringLiteral("Unit"), QStringLiteral("Wants"))),
            sorted({
                QStringLiteral("hyprshelld.service"),
                QStringLiteral("hyprshelld-configd.service"),
                QStringLiteral("hyprshelld-componentd.service"),
                QStringLiteral("hyprshelld-compositord.service"),
                QStringLiteral("hyprshelld-searchd.service"),
                QStringLiteral("hyprshelld-colord.service"),
                QStringLiteral("hyprshelld-surfaced.service"),
            })
        );
        QCOMPARE(
            target_->words(QStringLiteral("Unit"), QStringLiteral("After")),
            QStringList{QStringLiteral("graphical-session.target")}
        );
        QCOMPARE(
            target_->words(QStringLiteral("Unit"), QStringLiteral("PartOf")),
            QStringList{QStringLiteral("graphical-session.target")}
        );
        QCOMPARE(target_->words("Unit", "Requisite"), QStringList{"graphical-session.target"});
        QVERIFY(target_->values("Install", "WantedBy").isEmpty());

        QVERIFY(target_->values(QStringLiteral("Unit"), QStringLiteral("Requires")).isEmpty());
        QVERIFY(target_->values(QStringLiteral("Unit"), QStringLiteral("BindsTo")).isEmpty());
        QVERIFY(target_->values(QStringLiteral("Unit"), QStringLiteral("Upholds")).isEmpty());
        QVERIFY(!target_->words(QStringLiteral("Unit"), QStringLiteral("Wants"))
                     .contains(QStringLiteral("hyprshelld-settings.service")));
    }

    void wallpaperIsConditionalAndSurvivesCoordinatorRestart()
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
                 coordinator_.get(),
                 configd_.get(),
                 componentd_.get(),
                 compositord_.get(),
                 searchd_.get(),
                 colord_.get(),
                 surfaced_.get(),
             }) {
            QCOMPARE(
                sorted(service->words(QStringLiteral("Unit"), QStringLiteral("PartOf"))),
                sorted({
                    QStringLiteral("graphical-session.target"),
                    QStringLiteral("hyprshelld.target"),
                })
            );
            QCOMPARE(
                service->words(QStringLiteral("Unit"), QStringLiteral("After")),
                QStringList{QStringLiteral("graphical-session.target")}
            );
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
                QStringList{service == surfaced_.get()
                    ? QStringLiteral("10") : QStringLiteral("5")}
            );
            QCOMPARE(
                service->values(QStringLiteral("Service"), QStringLiteral("Slice")),
                QStringList{QStringLiteral("session-hyprshelld.slice")}
            );
            QCOMPARE(
                service->values(QStringLiteral("Service"), QStringLiteral("Restart")),
                QStringList{QStringLiteral("always")}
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
                QStringList{service == surfaced_.get()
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
            QVERIFY(service->values(QStringLiteral("Unit"), QStringLiteral("Requires")).isEmpty());
            const auto graphicalPrerequisite = service == coordinator_.get() || service == surfaced_.get()
                ? QStringList{QStringLiteral("graphical-session.target")} : QStringList{};
            QCOMPARE(service->words("Unit", "Requisite"), graphicalPrerequisite);
            QVERIFY(!service->words(QStringLiteral("Unit"), QStringLiteral("After"))
                         .contains(QStringLiteral("hyprshelld-surfaced.service")));
            QVERIFY(!service->words(QStringLiteral("Unit"), QStringLiteral("Wants"))
                         .contains(QStringLiteral("hyprshelld-surfaced.service")));
        }

        // A bad declarative process is quarantined after eight seconds. With
        // two-second retries, the safe-plan restart occurs well before the
        // surfaced unit can consume its ten-attempt, thirty-second budget.
        constexpr auto activationDeadlineSeconds = 8;
        constexpr auto surfacedRestartSeconds = 2;
        constexpr auto surfacedStartLimitBurst = 10;
        const auto startsThroughSafePlan =
            activationDeadlineSeconds / surfacedRestartSeconds + 2;
        QVERIFY(startsThroughSafePlan < surfacedStartLimitBurst);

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
            QStringList{QStringLiteral("dbus")}
        );
        QCOMPARE(
            coordinator_->values(QStringLiteral("Service"), QStringLiteral("BusName")),
            QStringList{QStringLiteral("org.hyprshelld.Coordinator1")}
        );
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
            surfaced_->values(QStringLiteral("Service"), QStringLiteral("Type")),
            QStringList{QStringLiteral("exec")}
        );
        QVERIFY(surfaced_->values(QStringLiteral("Service"), QStringLiteral("BusName")).isEmpty());
        QCOMPARE(
            surfaced_->words(QStringLiteral("Service"), QStringLiteral("ExecStart")),
            QStringList({
                QStringLiteral(HYPRSHELLD_QUICKSHELL_EXECUTABLE),
                QStringLiteral("--path"),
                QStringLiteral(HYPRSHELLD_INSTALL_SURFACED),
            })
        );
        QCOMPARE(
            sorted(surfaced_->words(
                QStringLiteral("Service"),
                QStringLiteral("Environment")
            )),
            sorted({
                QStringLiteral("QML_IMPORT_PATH=")
                    + QStringLiteral(HYPRSHELLD_INSTALL_QML),
                QStringLiteral("QS_DISABLE_CRASH_HANDLER=1"),
            })
        );
    }

    void configActivationMatchesServiceUnit()
    {
        QVERIFY(activation_->hasSection(QStringLiteral("D-BUS Service")));
        QCOMPARE(
            activation_->values(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("Name")
            ),
            configd_->values(QStringLiteral("Service"), QStringLiteral("BusName"))
        );
        QCOMPARE(
            activation_->values(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("SystemdService")
            ),
            QStringList{QStringLiteral("hyprshelld-configd.service")}
        );
        QCOMPARE(
            activation_->words(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("Exec")
            ),
            configd_->words(QStringLiteral("Service"), QStringLiteral("ExecStart"))
        );
        QVERIFY(activation_->values(
                                   QStringLiteral("D-BUS Service"),
                                   QStringLiteral("User")
        ).isEmpty());
    }

    void componentActivationMatchesServiceUnit()
    {
        QVERIFY(componentActivation_->hasSection(QStringLiteral("D-BUS Service")));
        QCOMPARE(
            componentActivation_->values(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("Name")
            ),
            componentd_->values(QStringLiteral("Service"), QStringLiteral("BusName"))
        );
        QCOMPARE(
            componentActivation_->values(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("SystemdService")
            ),
            QStringList{QStringLiteral("hyprshelld-componentd.service")}
        );
        QCOMPARE(
            componentActivation_->words(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("Exec")
            ),
            componentd_->words(QStringLiteral("Service"), QStringLiteral("ExecStart"))
        );
        QVERIFY(componentActivation_->values(
                                            QStringLiteral("D-BUS Service"),
                                            QStringLiteral("User")
        ).isEmpty());
    }

    void compositorActivationMatchesServiceUnit()
    {
        QVERIFY(compositorActivation_->hasSection(QStringLiteral("D-BUS Service")));
        QCOMPARE(
            compositorActivation_->values(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("Name")
            ),
            compositord_->values(QStringLiteral("Service"), QStringLiteral("BusName"))
        );
        QCOMPARE(
            compositorActivation_->values(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("SystemdService")
            ),
            QStringList{QStringLiteral("hyprshelld-compositord.service")}
        );
        QCOMPARE(
            compositorActivation_->words(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("Exec")
            ),
            compositord_->words(QStringLiteral("Service"), QStringLiteral("ExecStart"))
        );
        QVERIFY(compositorActivation_->values(
                                             QStringLiteral("D-BUS Service"),
                                             QStringLiteral("User")
        ).isEmpty());
    }

    void searchActivationMatchesServiceUnit()
    {
        QVERIFY(searchActivation_->hasSection(QStringLiteral("D-BUS Service")));
        QCOMPARE(
            searchActivation_->values(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("Name")
            ),
            searchd_->values(QStringLiteral("Service"), QStringLiteral("BusName"))
        );
        QCOMPARE(
            searchActivation_->values(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("SystemdService")
            ),
            QStringList{QStringLiteral("hyprshelld-searchd.service")}
        );
        QCOMPARE(
            searchActivation_->words(
                QStringLiteral("D-BUS Service"),
                QStringLiteral("Exec")
            ),
            searchd_->words(QStringLiteral("Service"), QStringLiteral("ExecStart"))
        );
        QVERIFY(searchActivation_->values(
                                         QStringLiteral("D-BUS Service"),
                                         QStringLiteral("User")
        ).isEmpty());
    }

    void colorActivationMatchesIndependentServiceUnit()
    {
        QVERIFY(colorActivation_->hasSection(QStringLiteral("D-BUS Service")));
        QCOMPARE(
            colorActivation_->values("D-BUS Service", "Name"),
            colord_->values("Service", "BusName")
        );
        QCOMPARE(
            colorActivation_->values("D-BUS Service", "SystemdService"),
            QStringList{QStringLiteral("hyprshelld-colord.service")}
        );
        QCOMPARE(
            colorActivation_->words("D-BUS Service", "Exec"),
            colord_->words("Service", "ExecStart")
        );
        QVERIFY(colorActivation_->values("D-BUS Service", "User").isEmpty());

        // Reading colors independently must not pull in the shell, surfaced,
        // the wallpaper process, or a coordinator restart dependency.
        for (const auto *relation : {"Wants", "Requires", "Requisite", "BindsTo", "Upholds"})
            QVERIFY2(colord_->values("Unit", QString::fromLatin1(relation)).isEmpty(), relation);
        QVERIFY(!colord_->words("Unit", "PartOf").contains("hyprshelld.service"));
        QVERIFY(!colord_->hasSection("Install"));
        QCOMPARE(colord_->values("Service", "NoNewPrivileges"), QStringList{"yes"});
        QCOMPARE(colord_->values("Service", "SystemCallArchitectures"), QStringList{"native"});
        QCOMPARE(colord_->words("Service", "RestrictAddressFamilies"), QStringList{"AF_UNIX"});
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
    std::unique_ptr<IniFile> surfaced_;
    std::unique_ptr<IniFile> activation_;
    std::unique_ptr<IniFile> componentActivation_;
    std::unique_ptr<IniFile> compositorActivation_;
    std::unique_ptr<IniFile> searchActivation_;
    std::unique_ptr<IniFile> colorActivation_;
};

QTEST_GUILESS_MAIN(SystemdUnitContractTest)

#include "systemd_unit_contract_test.moc"
