#pragma once

#include "core/Types.h"
#include "core/VaultStore.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QSharedPointer>
#include <QString>
#include <QTimer>
#include <QVideoFrame>
#include <QVideoSink>

#include <functional>

class AccountModel;
class ClipboardGuard;
class QEvent;

class AppController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString screen READ screen NOTIFY screenChanged)
    Q_PROPERTY(QString vaultPath READ vaultPath NOTIFY vaultPathChanged)
    Q_PROPERTY(bool hasVault READ hasVault NOTIFY vaultPathChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool writable READ writable NOTIFY writableChanged)
    Q_PROPERTY(QString writableLockInfo READ writableLockInfo NOTIFY writableLockInfoChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool cameraActive READ cameraActive NOTIFY cameraActiveChanged)
    Q_PROPERTY(bool autoLock READ autoLock WRITE setAutoLock NOTIFY autoLockChanged)
    Q_PROPERTY(AccountModel *accounts READ accounts CONSTANT)
    Q_PROPERTY(QString defaultVaultPath READ defaultVaultPath CONSTANT)

public:
    explicit AppController(QObject *parent = nullptr);
    ~AppController() override;

    QString screen() const { return m_screen; }
    QString vaultPath() const { return m_vaultPath; }
    bool hasVault() const;
    bool busy() const { return m_busy; }
    bool writable() const { return m_writable; }
    QString writableLockInfo() const;
    QString status() const { return m_status; }
    QString error() const { return m_error; }
    bool cameraActive() const { return m_cameraActive; }
    bool autoLock() const { return m_autoLockEnabled; }
    AccountModel *accounts() const { return m_accountModel; }
    QString defaultVaultPath() const;

    void setAutoLock(bool enabled);

    Q_INVOKABLE void setVaultPath(const QString &path);
    Q_INVOKABLE void clearVaultPath();
    Q_INVOKABLE void skipVaultPath();
    Q_INVOKABLE void createVault(const QString &password, const QString &confirmation);
    Q_INVOKABLE void unlock(const QString &password);
    Q_INVOKABLE void lock();
    Q_INVOKABLE void copyCode(const QString &id);
    Q_INVOKABLE void openAddAccount();
    Q_INVOKABLE void closeAddAccount();
    Q_INVOKABLE void openSettings();
    Q_INVOKABLE void closeSettings();
    Q_INVOKABLE void deleteAccount(const QString &id);
    Q_INVOKABLE bool addManualAccount(const QString &issuer, const QString &name,
                                      const QString &secretBase32,
                                      const QString &type, const QString &algorithm,
                                      int digits, int period, quint64 counter);
    Q_INVOKABLE void importUri(const QString &uri);
    Q_INVOKABLE void importImage(const QString &path);
    Q_INVOKABLE void startCamera();
    Q_INVOKABLE void stopCamera();
    Q_INVOKABLE void attachVideoSink(QVideoSink *sink);
    Q_INVOKABLE void setExternalUiOpen(bool open);
    Q_INVOKABLE void changePassword(const QString &oldPassword, const QString &newPassword);
    Q_INVOKABLE void clearError();
    Q_INVOKABLE bool setWritable(bool writable);
    Q_INVOKABLE bool takeOverWritable();
    Q_INVOKABLE void backgrounded();
    Q_INVOKABLE QString formatCode(const QString &code) const;

signals:
    void screenChanged();
    void vaultPathChanged();
    void busyChanged();
    void writableChanged();
    void writableLockInfoChanged();
    void statusChanged();
    void errorChanged();
    void cameraActiveChanged();
    void autoLockChanged();
    void qrScanned(const QString &uri);
    void minimizeRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onFrame(const QVideoFrame &frame);
    void onDecodeFinished();
    void onApplicationStateChanged(Qt::ApplicationState state);
    void onAutoLockTimeout();

private:
    void loadSettings();
    void saveSettings();
    void setScreen(const QString &screen);
    void setBusy(bool busy);
    void setWritableState(bool writable);
    void setStatus(const QString &status);
    void setError(const QString &error);
    void activateCamera();
    void setCameraActive(bool active);
    void startDecode(const QImage &image);
    void refreshAccounts();
    void startKdf(QByteArray password, const QByteArray &salt,
                  const KdfParams &params,
                  std::function<void(const QByteArray &)> callback);
    void lockAndClear();
    void restartAutoLockTimer();

    VaultStore m_vault;
    AccountModel *m_accountModel = nullptr;
    ClipboardGuard *m_clipboard = nullptr;
    QTimer *m_writableTimer = nullptr;
    QTimer *m_autoLockTimer = nullptr;
    QPointer<QVideoSink> m_cameraSink;
    QFutureWatcher<QSharedPointer<QString>> *m_decodeWatcher = nullptr;
    QImage m_pendingFrame;
    QElapsedTimer m_lastDecode;

    QString m_screen = QStringLiteral("location");
    QString m_vaultPath;
    bool m_busy = false;
    bool m_writable = false;
    QString m_status;
    QString m_error;
    bool m_cameraActive = false;
    bool m_autoLockEnabled = true;
    bool m_qrScanning = false;
    bool m_permissionRequestPending = false;
    bool m_externalUiOpen = false;
    quint64 m_lockGeneration = 0;
};
