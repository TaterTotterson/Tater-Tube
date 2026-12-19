#include "AppCore.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

QString AppCore::desktopUpdateInstallerPath() const {
    return QDir(m_appRoot).absoluteFilePath(QStringLiteral("scripts/install-steam-deck.sh"));
}

QString AppCore::desktopLauncherPath() const {
    const QByteArray configuredLauncher = qgetenv("TATER_TUBE_LAUNCHER");
    if (!configuredLauncher.isEmpty())
        return QString::fromUtf8(configuredLauncher);

    return QDir(QStandardPaths::writableLocation(QStandardPaths::HomeLocation))
        .absoluteFilePath(QStringLiteral(".local/bin/tater-tube"));
}

void AppCore::installDesktopUpdate()
{
    QVariantMap result = getUpdateInfo();
    result["ok"] = false;
    result["status"] = "error";
    if (m_updateInstallerProcess) {
        result["message"] = "AN UPDATE IS ALREADY RUNNING.";
        emit updateInstallFinished(result);
        return;
    }

    if (m_checkedDesktopUpdate.isEmpty()) {
        result["message"] = "CHECK FOR UPDATES BEFORE INSTALLING.";
        emit updateInstallFinished(result);
        return;
    }

    const QString installerPath = desktopUpdateInstallerPath();
    const QFileInfo bashInfo(QStringLiteral("/usr/bin/bash"));
    const QString bashPath = bashInfo.exists() ? bashInfo.absoluteFilePath()
                                               : QStringLiteral("bash");
    auto *process = new QProcess(this);
    m_updateInstallerProcess = process;
    m_updateInstallerOutput.clear();
    process->setProgram(bashPath);
    process->setArguments({installerPath, QStringLiteral("--in-app-update")});
    process->setProcessChannelMode(QProcess::MergedChannels);

    QProcessEnvironment updateEnvironment = QProcessEnvironment::systemEnvironment();
    // The portable launcher adds bundled libraries for Tater Tube itself.
    // Host tools used by the installer (curl, tar, zstd) must resolve against
    // SteamOS, otherwise a bundled library can be paired with an incompatible
    // system dependency.
    updateEnvironment.remove(QStringLiteral("LD_LIBRARY_PATH"));
    updateEnvironment.remove(QStringLiteral("LD_PRELOAD"));
    // Pin the installer to the version shown in the confirmation dialog.
    const auto archive = m_checkedDesktopUpdate.value("binary_archive").toString();
    updateEnvironment.insert("TATER_TUBE_RELEASE_ASSET_BASE", archive.left(archive.lastIndexOf('/')));
    updateEnvironment.insert("TATER_TUBE_EXPECTED_SHA256", m_checkedDesktopUpdate.value("binary_sha256").toString());
    const QString launcherPath = desktopLauncherPath();
    const QFileInfo launcherInfo(launcherPath);
    if (launcherInfo.exists()) {
        updateEnvironment.insert(QStringLiteral("TATER_TUBE_LAUNCHER"), launcherPath);
        updateEnvironment.insert(QStringLiteral("TATER_TUBE_BIN_DIR"),
                                 launcherInfo.absolutePath());
    }

    // A normal manual install lives at <install base>/app/usr/share/240mp.
    // Preserve a custom install base when the first installer used one.
    QDir installedAppDir(m_appRoot);
    if (installedAppDir.cdUp() && installedAppDir.cdUp() && installedAppDir.cdUp()
        && installedAppDir.dirName() == QStringLiteral("app")) {
        updateEnvironment.insert(QStringLiteral("TATER_TUBE_INSTALL_BASE"),
                                 QFileInfo(installedAppDir.absolutePath()).absolutePath());
    }
    process->setProcessEnvironment(updateEnvironment);

    connect(process, &QProcess::readyReadStandardOutput, this, [this, process]() {
        const QByteArray chunk = process->readAllStandardOutput();
        m_updateInstallerOutput.append(chunk);
        constexpr qsizetype maxOutputBytes = 128 * 1024;
        if (m_updateInstallerOutput.size() > maxOutputBytes)
            m_updateInstallerOutput = m_updateInstallerOutput.right(maxOutputBytes);

        if (chunk.contains("Downloading Tater-Tube-Steam-")) {
            emit updateInstallProgress({{"message", "DOWNLOADING UPDATE..."}, {"detail", "KEEP TATER TUBE OPEN"}});
        } else if (chunk.contains("Extracting Tater Tube")) {
            emit updateInstallProgress({{"message", "INSTALLING UPDATE..."}, {"detail", "VERIFYING AND UNPACKING"}});
        } else if (chunk.contains("Downloading Steam library artwork")) {
            emit updateInstallProgress({{"message", "UPDATING ARTWORK..."}, {"detail", "ALMOST FINISHED"}});
        }
    });

    connect(process,
            qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this,
            [this, process](int exitCode, QProcess::ExitStatus exitStatus) {
        m_updateInstallerOutput.append(process->readAllStandardOutput());

        QFile logFile(QDir(m_dataRoot).absoluteFilePath(QStringLiteral("update.log")));
        if (logFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
            logFile.write(m_updateInstallerOutput);

        QVariantMap finished = getUpdateInfo();
        const bool installed = exitStatus == QProcess::NormalExit && exitCode == 0;
        finished["ok"] = installed;

        m_updateInstallerProcess = nullptr;
        process->deleteLater();

        if (!installed) {
            finished["status"] = "error";
            finished["message"] = "UPDATE FAILED. DETAILS WERE SAVED TO UPDATE.LOG.";
            emit updateInstallFinished(finished);
            return;
        }

        const QString updatedLauncherPath = desktopLauncherPath();
        const QFileInfo updatedLauncherInfo(updatedLauncherPath);
        QProcess launcher;
        launcher.setProgram(updatedLauncherPath);
        launcher.setWorkingDirectory(updatedLauncherInfo.absolutePath());
        auto env = QProcessEnvironment::systemEnvironment();
        for (const auto *key : {"LD_LIBRARY_PATH", "LD_PRELOAD", "QT_PLUGIN_PATH", "QML2_IMPORT_PATH", "APP_ROOT"})
            env.remove(key);
        launcher.setProcessEnvironment(env);
        const bool restartStarted = updatedLauncherInfo.isExecutable() && launcher.startDetached();

        finished["status"] = "installed";
        finished["restarting"] = restartStarted;
        finished["message"] = restartStarted
            ? "UPDATE COMPLETE. RESTARTING TATER TUBE..."
            : "UPDATE COMPLETE. REOPEN TATER TUBE TO USE IT.";
        emit updateInstallFinished(finished);

        if (restartStarted)
            QTimer::singleShot(750, QCoreApplication::instance(), &QCoreApplication::quit);
    });

    process->start();
    if (!process->waitForStarted(1500)) {
        result["message"] = "COULD NOT START THE DESKTOP UPDATE INSTALLER.";
        m_updateInstallerProcess = nullptr;
        process->deleteLater();
        emit updateInstallFinished(result);
        return;
    }

    result["ok"] = true;
    result["status"] = "started";
    result["message"] = "DOWNLOADING AND INSTALLING UPDATE...";
    emit updateInstallFinished(result);
}
