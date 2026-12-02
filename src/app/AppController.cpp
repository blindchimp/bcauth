#include "app/AppController.h"

#include "app/AccountModel.h"
#include "app/ClipboardGuard.h"
#include "core/Base32.h"
#include "core/Kdf.h"
#include "core/MigrationParser.h"
#include "core/QrDecoder.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QImage>
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
#  include <QPermissions>
#endif
#include <QSettings>
#include <QUrl>
#include <QUuid>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtConcurrent/QtConcurrentRun>

#include <memory>

AppController::AppController(QObject *parent)
    : QObject(parent)
    , m_accountModel(new AccountModel(this))
    , m_clipboard(new ClipboardGuard(this))
{
    m_writableTimer = new QTimer(this);
    m_writableTimer->setInterval(15000);
    connect(m_writableTimer, &QTimer::timeout, this, [this]() {
        if (!m_writable)
            return;
        QString error;
        if (!m_vault.verifyWritable(&error)) {
            setWritableState(false);
            setError(error);
            return;
        }
        m_vault.refreshWritableLock();
    });
    loadSettings();

    connect(qGuiApp, &QGuiApplication::applicationStateChanged,
            this, &AppController::onApplicationStateChanged);
    connect(qGuiApp, &QCoreApplication::aboutToQuit, this, [this]() {
        lockAndClear();
    });

    if (m_vaultPath.isEmpty()) {
        setScreen(QStringLiteral("location"));
    } else if (VaultStore::vaultExists(m_vaultPath)) {
        setScreen(QStringLiteral("unlock"));
    } else {
        setScreen(QStringLiteral("create"));
    }
}

AppController::~AppController()
{
    m_clipboard->clearNow();
    m_vault.lock();
}

bool AppController::hasVault() const
{
    return VaultStore::vaultExists(m_vaultPath);
}

QString AppController::defaultVaultPath() const
{
    return VaultStore::defaultPath();
}

void AppController::setVaultPath(const QString &path)
{
    QString chosen = path.trimmed();
    if (chosen.isEmpty()) {
        clearVaultPath();
        return;
    }

    const QUrl chosenUrl = QUrl::fromUserInput(chosen);
    if (chosenUrl.isLocalFile())
        chosen = chosenUrl.toLocalFile();

    if (m_vault.isUnlocked() && chosen != m_vaultPath)
        lock();

    if (QFileInfo(chosen).isDir())
        chosen = QDir(chosen).filePath(QStringLiteral("bcauth.sqlite"));

    m_vaultPath = chosen;
    saveSettings();
    setError(QString());
    emit vaultPathChanged();

    if (VaultStore::vaultExists(m_vaultPath))
        setScreen(QStringLiteral("unlock"));
    else
        setScreen(QStringLiteral("create"));
}

void AppController::clearVaultPath()
{
    if (m_vault.isUnlocked())
        lock();
    m_vaultPath.clear();
    saveSettings();
    setError(QString());
    emit vaultPathChanged();
    setScreen(QStringLiteral("location"));
}

void AppController::skipVaultPath()
{
    setVaultPath(defaultVaultPath());
}

void AppController::createVault(const QString &password, const QString &confirmation)
{
    if (m_busy)
        return;
    if (m_vaultPath.isEmpty()) {
        m_vaultPath = defaultVaultPath();
        saveSettings();
        emit vaultPathChanged();
    }
    if (password.isEmpty()) {
        setError(QStringLiteral("Password cannot be empty"));
        return;
    }
    if (password != confirmation) {
        setError(QStringLiteral("Passwords do not match"));
        return;
    }
    if (VaultStore::vaultExists(m_vaultPath)) {
        setError(QStringLiteral("A vault already exists at that location"));
        return;
    }

    VaultMeta meta;
    meta.formatVersion = 1;
    meta.vaultId = Kdf::randomBytes(16);
    meta.salt = Kdf::randomBytes(Kdf::SaltSize);
    meta.kdf = Kdf::defaults();
    meta.revision = 0;

    setError(QString());
    setBusy(true);
    setStatus(QStringLiteral("Creating vault…"));

    startKdf(password, meta.salt, meta.kdf,
             [this, meta](const QByteArray &key) {
        if (key.isEmpty()) {
            setBusy(false);
            setStatus(QString());
            setError(QStringLiteral("Unable to derive vault key"));
            return;
        }

        QString error;
        if (!m_vault.createWithKey(m_vaultPath, meta, key, &error)) {
            setBusy(false);
            setStatus(QString());
            setError(error);
            return;
        }

        refreshAccounts();
        setWritableState(false);
        setBusy(false);
        setStatus(QStringLiteral("Vault created"));
        setScreen(QStringLiteral("accounts"));
        emit vaultPathChanged();
    });
}

void AppController::unlock(const QString &password)
{
    if (m_busy)
        return;

    VaultMeta meta;
    QString error;
    if (!VaultStore::readMeta(m_vaultPath, &meta, &error)) {
        setError(error);
        return;
    }

    setError(QString());
    setBusy(true);
    setStatus(QStringLiteral("Unlocking vault…"));

    startKdf(password, meta.salt, meta.kdf,
             [this, meta](const QByteArray &key) {
        if (key.isEmpty()) {
            setBusy(false);
            setStatus(QString());
            setError(QStringLiteral("Unable to derive vault key"));
            return;
        }

        QString unlockError;
        if (!m_vault.unlockWithKey(m_vaultPath, meta, key, &unlockError)) {
            setBusy(false);
            setStatus(QString());
            setError(unlockError.isEmpty()
                         ? QStringLiteral("Unable to unlock vault")
                         : unlockError);
            return;
        }

        refreshAccounts();
        setWritableState(false);
        setBusy(false);
        setStatus(QString());
        setScreen(QStringLiteral("accounts"));
    });
}

void AppController::lock()
{
    ++m_lockGeneration;
    m_clipboard->clearNow();
    m_vault.lock();
    m_accountModel->clear();
    setWritableState(false);
    setStatus(QString());
    setError(QString());

    if (m_vaultPath.isEmpty())
        setScreen(QStringLiteral("location"));
    else if (VaultStore::vaultExists(m_vaultPath))
        setScreen(QStringLiteral("unlock"));
    else
        setScreen(QStringLiteral("create"));
}

void AppController::copyCode(const QString &id)
{
    const Account *account = m_vault.findAccount(id);
    if (!account) {
        setError(QStringLiteral("Account not found"));
        return;
    }

    const QString code = m_accountModel->codeForId(id);
    if (code.isEmpty()) {
        setError(QStringLiteral("Unable to generate code"));
        return;
    }

    const bool hotp = account->type == OtpType::Hotp;
    m_clipboard->copy(code, 30000);
    setStatus(QStringLiteral("Code copied to clipboard"));

    if (hotp) {
        QString error;
        if (!m_vault.incrementCounter(id, &error)) {
            if (!m_vault.isWritable())
                setWritableState(false);
            setError(error);
        } else {
            refreshAccounts();
        }
    }
}

void AppController::openAddAccount()
{
    if (!m_vault.isUnlocked()) {
        setError(QStringLiteral("Vault is locked"));
        return;
    }
    if (!m_writable) {
        setError(QStringLiteral("Enable writable mode first"));
        return;
    }
    setError(QString());
    setScreen(QStringLiteral("add"));
}

void AppController::closeAddAccount()
{
    if (m_vault.isUnlocked())
        setScreen(QStringLiteral("accounts"));
}

void AppController::openSettings()
{
    if (!m_vault.isUnlocked()) {
        setError(QStringLiteral("Vault is locked"));
        return;
    }
    setError(QString());
    setScreen(QStringLiteral("settings"));
}

void AppController::closeSettings()
{
    if (m_vault.isUnlocked())
        setScreen(QStringLiteral("accounts"));
}

void AppController::deleteAccount(const QString &id)
{
    if (!m_writable) {
        setError(QStringLiteral("Enable writable mode first"));
        return;
    }
    QString error;
    if (!m_vault.deleteAccount(id, &error)) {
        if (!m_vault.isWritable())
            setWritableState(false);
        setError(error);
        return;
    }
    refreshAccounts();
    setStatus(QStringLiteral("Account deleted"));
}

bool AppController::addManualAccount(const QString &issuer, const QString &name,
                                     const QString &secretBase32,
                                     const QString &type, const QString &algorithm,
                                     int digits, int period, quint64 counter)
{
    if (!m_writable) {
        setError(QStringLiteral("Enable writable mode first"));
        return false;
    }
    const QByteArray secret = Base32::decode(secretBase32);
    if (secret.isEmpty()) {
        setError(QStringLiteral("Invalid Base32 secret"));
        return false;
    }

    bool typeOk = false;
    const OtpType otpType = otpTypeFromName(type, &typeOk);
    if (!typeOk) {
        setError(QStringLiteral("Invalid OTP type"));
        return false;
    }

    bool algorithmOk = false;
    const OtpAlgorithm otpAlgorithm = otpAlgorithmFromName(algorithm, &algorithmOk);
    if (!algorithmOk) {
        setError(QStringLiteral("Invalid OTP algorithm"));
        return false;
    }

    if (digits != 6 && digits != 8) {
        setError(QStringLiteral("Digits must be 6 or 8"));
        return false;
    }
    if (otpType == OtpType::Totp && period <= 0) {
        setError(QStringLiteral("Period must be positive"));
        return false;
    }

    Account account;
    account.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    account.issuer = issuer.trimmed();
    account.name = name.trimmed().isEmpty() ? issuer.trimmed() : name.trimmed();
    account.secret = secret;
    account.type = otpType;
    account.algorithm = otpAlgorithm;
    account.digits = digits;
    account.period = period > 0 ? period : 30;
    account.counter = counter;
    account.createdAt = QDateTime::currentSecsSinceEpoch();

    QString error;
    if (!m_vault.addAccount(account, &error)) {
        if (!m_vault.isWritable())
            setWritableState(false);
        setError(error);
        return false;
    }

    refreshAccounts();
    setStatus(QStringLiteral("Account added"));
    return true;
}

void AppController::importUri(const QString &uri)
{
    if (!m_writable) {
        setError(QStringLiteral("Enable writable mode first"));
        return;
    }
    QString error;
    const MigrationResult result = MigrationParser::parseUri(uri, &error);
    if (result.accounts.isEmpty()) {
        setError(error.isEmpty() ? QStringLiteral("No accounts found") : error);
        return;
    }

    int imported = 0;
    for (Account account : result.accounts) {
        if (m_vault.hasAccount(account.issuer, account.name, account.secret))
            continue;
        if (account.id.isEmpty())
            account.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (account.createdAt <= 0)
            account.createdAt = QDateTime::currentSecsSinceEpoch();
        QString addError;
        if (!m_vault.addAccount(account, &addError)) {
            if (!m_vault.isWritable())
                setWritableState(false);
            setError(addError);
            refreshAccounts();
            return;
        }
        ++imported;
    }

    refreshAccounts();
    if (imported == 0)
        setStatus(QStringLiteral("Those accounts are already present"));
    else
        setStatus(QStringLiteral("Imported %1 account(s)").arg(imported));
    setError(QString());
}

void AppController::importImage(const QString &path)
{
    const QUrl url = QUrl::fromUserInput(path);
    const QString file = url.isLocalFile() ? url.toLocalFile() : path;

    QImage image(file);
    if (image.isNull()) {
        setError(QStringLiteral("Unable to open image"));
        return;
    }

    const QString uri = QrDecoder::decode(image);
    if (uri.isEmpty()) {
        setError(QStringLiteral("No QR code found in image"));
        return;
    }

    importUri(uri);
}

void AppController::startCamera()
{
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    QCameraPermission permission;
    const Qt::PermissionStatus status = qApp->checkPermission(permission);
    if (status == Qt::PermissionStatus::Denied) {
        setError(QStringLiteral("Camera permission was denied"));
        return;
    }
    if (status == Qt::PermissionStatus::Undetermined) {
        qApp->requestPermission(permission, this, [this](const QPermission &result) {
            if (result.status() == Qt::PermissionStatus::Granted)
                startCamera();
            else
                setError(QStringLiteral("Camera permission was denied"));
        });
        return;
    }
#endif

    m_cameraActive = true;
    m_qrScanning = false;
    setStatus(QStringLiteral("Point the camera at the export QR code"));
}

void AppController::stopCamera()
{
    m_cameraActive = false;
}

void AppController::attachVideoSink(QVideoSink *sink)
{
    if (m_cameraSink == sink)
        return;
    if (m_cameraSink)
        disconnect(m_cameraSink.data(), nullptr, this, nullptr);
    m_cameraSink = sink;
    if (m_cameraSink) {
        connect(m_cameraSink.data(), &QVideoSink::videoFrameChanged,
                this, &AppController::onFrame);
    }
}

void AppController::changePassword(const QString &oldPassword, const QString &newPassword)
{
    Q_UNUSED(oldPassword)
    if (m_busy)
        return;
    if (!m_vault.isUnlocked()) {
        setError(QStringLiteral("Vault is locked"));
        return;
    }
    if (newPassword.isEmpty()) {
        setError(QStringLiteral("Password cannot be empty"));
        return;
    }

    VaultMeta meta = m_vault.meta();
    meta.salt = Kdf::randomBytes(Kdf::SaltSize);

    setError(QString());
    setBusy(true);
    setStatus(QStringLiteral("Changing password…"));

    startKdf(newPassword, meta.salt, meta.kdf,
             [this, meta](const QByteArray &key) {
        if (key.isEmpty()) {
            setBusy(false);
            setStatus(QString());
            setError(QStringLiteral("Unable to derive vault key"));
            return;
        }

        QString error;
        if (!m_vault.changePasswordWithKey(meta, key, &error)) {
            if (!m_vault.isWritable())
                setWritableState(false);
            setBusy(false);
            setStatus(QString());
            setError(error);
            return;
        }

        setBusy(false);
        setStatus(QStringLiteral("Password changed"));
    });
}

void AppController::clearError()
{
    setError(QString());
}

void AppController::backgrounded()
{
    lockAndClear();
}

bool AppController::setWritable(bool writable)
{
    if (!m_vault.isUnlocked()) {
        setError(QStringLiteral("Vault is locked"));
        return false;
    }
    if (!writable) {
        m_vault.releaseWritable();
        setWritableState(false);
        return true;
    }

    QString error;
    if (!m_vault.setWritable(true, &error)) {
        setError(error);
        return false;
    }
    setWritableState(true);
    return true;
}

bool AppController::takeOverWritable()
{
    if (!m_vault.isUnlocked()) {
        setError(QStringLiteral("Vault is locked"));
        return false;
    }
    QString error;
    if (!m_vault.takeOverWritable(&error)) {
        setError(error);
        return false;
    }
    setWritableState(true);
    return true;
}

QString AppController::writableLockInfo() const
{
    return m_vault.writableLockInfo();
}

void AppController::setWritableState(bool writable)
{
    if (m_writable == writable)
        return;
    m_writable = writable;
    if (m_writable)
        m_writableTimer->start();
    else
        m_writableTimer->stop();
    emit writableChanged();
}

QString AppController::formatCode(const QString &code) const
{
    QString formatted;
    for (int i = 0; i < code.size(); ++i) {
        if (i > 0 && i % 3 == 0)
            formatted.append(QLatin1Char(' '));
        formatted.append(code.at(i));
    }
    return formatted;
}

void AppController::onFrame(const QVideoFrame &frame)
{
    if (!m_cameraActive || m_qrScanning || !frame.isValid())
        return;

    const QImage image = frame.toImage();
    if (image.isNull())
        return;

    const QString uri = QrDecoder::decode(image);
    if (uri.isEmpty())
        return;

    m_qrScanning = true;

    // Do not stop the camera or emit qrScanned synchronously here.
    // QVideoSink::videoFrameChanged is emitted from QV4L2Camera::readFrame(),
    // which continues to use its capture buffers after the signal returns.
    // Deactivating the QCamera from this callback frees those buffers and
    // crashes the ffmpeg plugin. Defer to the next event-loop iteration.
    QMetaObject::invokeMethod(this, [this, uri]() {
        stopCamera();
        emit qrScanned(uri);
        importUri(uri);
    }, Qt::QueuedConnection);
}

void AppController::onApplicationStateChanged(Qt::ApplicationState state)
{
    if (state == Qt::ApplicationActive)
        return;

    bool shouldLock = state == Qt::ApplicationSuspended
                      || state == Qt::ApplicationHidden;
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    shouldLock = shouldLock || state == Qt::ApplicationInactive;
#endif

    if (shouldLock)
        lockAndClear();
}

void AppController::loadSettings()
{
    QSettings settings;
    m_vaultPath = settings.value(QStringLiteral("vault/path")).toString();
}

void AppController::saveSettings()
{
    QSettings settings;
    if (m_vaultPath.isEmpty())
        settings.remove(QStringLiteral("vault/path"));
    else
        settings.setValue(QStringLiteral("vault/path"), m_vaultPath);
}

void AppController::setScreen(const QString &screen)
{
    if (m_screen == screen)
        return;
    m_screen = screen;
    emit screenChanged();
}

void AppController::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void AppController::setStatus(const QString &status)
{
    if (m_status == status)
        return;
    m_status = status;
    emit statusChanged();
}

void AppController::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}

void AppController::refreshAccounts()
{
    m_accountModel->setAccounts(m_vault.accounts());
}

void AppController::startKdf(const QString &password, const QByteArray &salt,
                             const KdfParams &params,
                             std::function<void(const QByteArray &)> callback)
{
    auto error = std::make_shared<QString>();
    auto *watcher = new QFutureWatcher<QByteArray>(this);
    const quint64 generation = m_lockGeneration;

    connect(watcher, &QFutureWatcher<QByteArray>::finished, this,
            [this, watcher, error, callback, generation]() {
        const QByteArray key = watcher->result();
        watcher->deleteLater();

        if (generation != m_lockGeneration) {
            setBusy(false);
            return;
        }

        if (key.isEmpty()) {
            if (!error->isEmpty())
                setError(*error);
            else
                setError(QStringLiteral("Unable to derive vault key"));
        }
        callback(key);
    });

    watcher->setFuture(QtConcurrent::run([password, salt, params, error]() {
        return Kdf::derive(password, salt, params, error.get());
    }));
}

void AppController::lockAndClear()
{
    ++m_lockGeneration;
    m_clipboard->clearNow();
    if (m_vault.isUnlocked())
        lock();
}
