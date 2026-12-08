#include "app/AppController.h"
#include "app/DesktopIntegration.h"

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle(QStringLiteral("Material"));
    QCoreApplication::setOrganizationName(QStringLiteral("bcauth"));
    QCoreApplication::setApplicationName(QStringLiteral("bcauth"));
    QCoreApplication::setApplicationVersion(QStringLiteral(APP_VERSION));

    QString versionTitle = QStringLiteral("bcauth v%1+%2 (%3)")
                               .arg(QStringLiteral(APP_VERSION_MAJOR),
                                    QStringLiteral(APP_VERSION_BUILD),
                                    QStringLiteral(APP_GIT_SHA));
#ifdef APP_BUILD_DEBUG
    versionTitle += QStringLiteral(" [debug]");
#endif

    // Give the window/taskbar a real icon on Linux. The desktop file name lets
    // Wayland compositors match the window to bcauth.desktop (and its icon).
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
    QGuiApplication::setDesktopFileName(QStringLiteral("bcauth"));

    // Register the launcher entry and icon on first run so the AppImage appears
    // in the desktop menu without requiring a separate integration tool.
    DesktopIntegration::ensureInstalled();

    AppController controller;

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("app"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("appVersionTitle"), versionTitle);

    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed,
        &app, []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);

    engine.loadFromModule(QStringLiteral("BcauthApp"), QStringLiteral("Main"));

    return app.exec();
}
