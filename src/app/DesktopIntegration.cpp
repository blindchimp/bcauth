#include "app/DesktopIntegration.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

namespace {

QString execField(const QString &path)
{
    QString escaped = path;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    escaped.replace(QLatin1Char('`'), QStringLiteral("\\`"));
    escaped.replace(QLatin1Char('$'), QStringLiteral("\\$"));
    escaped.replace(QLatin1Char('%'), QStringLiteral("%%"));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QString desktopEntry(const QString &execPath, const QString &iconPath)
{
    // Use an absolute icon path. Unlike an icon-theme name, this does not depend
    // on the desktop's icon cache being refreshed or on hicolor merging, which
    // is what makes it show up reliably right after first run.
    const QStringList lines = {
        QStringLiteral("[Desktop Entry]"),
        QStringLiteral("Type=Application"),
        QStringLiteral("Name=bcauth"),
        QStringLiteral("GenericName=Authenticator"),
        QStringLiteral("Comment=Simple OTP authenticator"),
        QStringLiteral("Exec=") + execField(execPath),
        QStringLiteral("Icon=") + iconPath,
        QStringLiteral("Terminal=false"),
        QStringLiteral("Categories=Utility;Security;"),
        QStringLiteral("Keywords=OTP;TOTP;HOTP;2FA;Authenticator;"),
        QStringLiteral("StartupWMClass=bcauth"),
    };
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

bool writeIfChanged(const QString &path, const QByteArray &data)
{
    QFile existing(path);
    if (existing.open(QIODevice::ReadOnly) && existing.readAll() == data)
        return false;

    QDir().mkpath(QFileInfo(path).absolutePath());

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(data);
    return file.commit();
}

} // namespace

void DesktopIntegration::ensureInstalled()
{
#ifdef Q_OS_LINUX
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    const bool isAppImage = !appImage.isEmpty();

    // A normal package install is expected to provide the desktop entry itself.
    // Only fall back to self-registration when nothing is installed yet.
    if (!isAppImage) {
        const QString existing = QStandardPaths::locate(
            QStandardPaths::ApplicationsLocation, QStringLiteral("bcauth.desktop"));
        if (!existing.isEmpty())
            return;
    }

    const QString dataHome =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString appsDir =
        QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    if (dataHome.isEmpty() || appsDir.isEmpty())
        return;

    // An AppImage is mounted at a temporary path each run, so point the entry at
    // the AppImage file itself rather than at the executable inside the mount.
    const QString execPath =
        isAppImage ? appImage : QCoreApplication::applicationFilePath();

    const QString iconPath =
        dataHome + QStringLiteral("/icons/hicolor/256x256/apps/bcauth.png");

    bool changed = false;

    QFile icon(QStringLiteral(":/icon.png"));
    if (icon.open(QIODevice::ReadOnly)) {
        const QByteArray png = icon.readAll();
        changed |= writeIfChanged(iconPath, png);
        // Also drop it in the unthemed pixmaps directory, which some desktops
        // use as a fallback when resolving icons by name.
        changed |= writeIfChanged(dataHome + QStringLiteral("/pixmaps/bcauth.png"), png);
    }

    changed |= writeIfChanged(appsDir + QStringLiteral("/bcauth.desktop"),
                              desktopEntry(execPath, iconPath).toUtf8());

    if (!changed)
        return;

    // Ask the caches to notice the new files. Not all desktops need this, and
    // the tools are optional, so failures are harmless.
    if (!QStandardPaths::findExecutable(QStringLiteral("update-desktop-database")).isEmpty())
        QProcess::startDetached(QStringLiteral("update-desktop-database"), {appsDir});

    if (!QStandardPaths::findExecutable(QStringLiteral("gtk-update-icon-cache")).isEmpty()) {
        QProcess::startDetached(QStringLiteral("gtk-update-icon-cache"),
                                {QStringLiteral("-f"), QStringLiteral("-t"),
                                 dataHome + QStringLiteral("/icons/hicolor")});
    }
#endif
}
