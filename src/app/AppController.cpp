#include "app/AppController.h"

#include "app/AccountModel.h"
#include "app/ClipboardGuard.h"
#include "core/Base32.h"
#include "core/Kdf.h"
#include "core/MigrationParser.h"
#include "core/QrDecoder.h"
#include "core/Secure.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QImage>
#include <QPermissions>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtConcurrent/QtConcurrentRun>

#include <memory>
#include <utility>

#include <QSharedPointer>

namespace {

constexpr int kAutoLockIntervalMs = 5 * 60 * 1000;

// QFuture keeps its result alive until the watcher/future is destroyed. Give
// the stored buffer a deleter that wipes it, so an early shutdown cannot leave
// a derived key behind in the thread pool's result storage.
QSharedPointer<QByteArray> makeSecretBytes(QByteArray bytes)
{
    return QSharedPointer<QByteArray>(
        new QByteArray(std::move(bytes)),
        [](QByteArray *value) {
            Secure::clear(*value);
            delete value;
        });
}

QSharedPointer<QString> makeSecretString(QString text)
{
    return QSharedPointer<QString>(
        new QString(std::move(text)),
        [](QString *value) {
            Secure::clear(*value);
            delete value;
        });
}

bool platformSupportsMinimize()
{
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS) || defined(Q_OS_WASM)
    return false;
#else
    return true;
#endif
}

QSettings makeSettings()
{
#ifdef Q_OS_WIN
    // Keep settings out of the registry: store them as an INI file in the
    // app's roaming data directory (%APPDATA%\bcauth\bcauth\settings.ini).
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return QSettings(QDir(dir).filePath(QStringLiteral("settings.ini")),
                     QSettings::IniFormat);
#else
    return QSettings();
#endif
}

} // namespace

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

    m_autoLockTimer = new QTimer(this);
    m_autoLockTimer->setSingleShot(true);
    m_autoLockTimer->setInterval(kAutoLockIntervalMs);
    connect(m_autoLockTimer, &QTimer::timeout,
            this, &AppController::onAutoLockTimeout);
    qApp->installEventFilter(this);

    loadSettings();

    m_decodeWatcher = new QFutureWatcher<QSharedPointer<QString>>(this);
    connect(m_decodeWatcher, &QFutureWatcher<QSharedPointer<QString>>::finished,
            this, &AppController::onDecodeFinished);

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

    startKdf(password.toUtf8(), meta.salt, meta.kdf,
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
        restartAutoLockTimer();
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

    startKdf(password.toUtf8(), meta.salt, meta.kdf,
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
        restartAutoLockTimer();
    });
}

void AppController::lock()
{
    // Release the camera before the UI moves to the unlock page; the preview
    // would otherwise keep running behind the lock screen.
    m_autoLockTimer->stop();
    stopCamera();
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

    QString code = m_accountModel->codeForId(id);
    if (code.isEmpty()) {
        setError(QStringLiteral("Unable to generate code"));
        return;
    }

    const bool hotp = account->type == OtpType::Hotp;
    m_clipboard->copy(code, 30000);
    Secure::clear(code);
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
    // The guard file may have been created or removed by another instance
    // while this one sat idle, so re-read it whenever the page opens.
    emit writableLockInfoChanged();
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
    QByteArray secret = Base32::decode(secretBase32);
    if (secret.isEmpty()) {
        setError(QStringLiteral("Invalid Base32 secret"));
        return false;
    }

    bool typeOk = false;
    const OtpType otpType = otpTypeFromName(type, &typeOk);
    if (!typeOk) {
        setError(QStringLiteral("Invalid OTP type"));
        Secure::clear(secret);
        return false;
    }

    bool algorithmOk = false;
    const OtpAlgorithm otpAlgorithm = otpAlgorithmFromName(algorithm, &algorithmOk);
    if (!algorithmOk) {
        setError(QStringLiteral("Invalid OTP algorithm"));
        Secure::clear(secret);
        return false;
    }

    if (digits != 6 && digits != 8) {
        setError(QStringLiteral("Digits must be 6 or 8"));
        Secure::clear(secret);
        return false;
    }
    if (otpType == OtpType::Totp && period <= 0) {
        setError(QStringLiteral("Period must be positive"));
        Secure::clear(secret);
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
    const bool added = m_vault.addAccount(account, &error);
    Secure::clear(secret);
    if (!added) {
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

    QString uri = QrDecoder::decode(image);
    if (uri.isEmpty()) {
        setError(QStringLiteral("No QR code found in image"));
        return;
    }

    importUri(uri);
    Secure::clear(uri);
}

void AppController::startCamera()
{
    if (m_cameraActive)
        return;

    if (!m_vault.isUnlocked() || m_screen != QStringLiteral("add")) {
        setError(QStringLiteral("Open the import page before scanning"));
        return;
    }

    // Windows and Linux always report the camera permission as granted. On
    // Android, iOS and macOS the system only prompts once the app asks for it;
    // checking the permission alone never brings up the dialog. Qt's camera
    // backend additionally just refuses to attach the capture device while the
    // permission is not granted, so the request has to happen here.
    const QCameraPermission permission;
    const Qt::PermissionStatus status = qApp->checkPermission(permission);
    if (status == Qt::PermissionStatus::Granted) {
        activateCamera();
        return;
    }

    if (status == Qt::PermissionStatus::Denied) {
        setStatus(QString());
        setError(QStringLiteral("Camera access is denied. Allow camera access for bcauth "
                                "in the system privacy settings and try again."));
        return;
    }

    // The permission prompt pauses the app on Android and iOS. Remember that
    // the pause is ours so the vault is not locked while the prompt is up.
    m_permissionRequestPending = true;
    qApp->requestPermission(permission, this, [this](const QPermission &result) {
        m_permissionRequestPending = false;

        // The user may have left the import page while the prompt was shown.
        if (!m_vault.isUnlocked() || m_screen != QStringLiteral("add"))
            return;

        if (result.status() == Qt::PermissionStatus::Granted) {
            activateCamera();
        } else {
            setStatus(QString());
            setError(QStringLiteral("Camera access is denied. Allow camera access for bcauth "
                                    "in the system privacy settings and try again."));
        }
    });
}

void AppController::activateCamera()
{
    if (!m_vault.isUnlocked() || m_screen != QStringLiteral("add")) {
        setCameraActive(false);
        return;
    }

    m_qrScanning = false;
    m_pendingFrame = QImage();
    m_lastDecode.invalidate();
    setError(QString());
    setStatus(QStringLiteral("Point the camera at the export QR code"));
    setCameraActive(true);
}

void AppController::stopCamera()
{
    m_qrScanning = false;
    m_pendingFrame = QImage();
    m_lastDecode.invalidate();
    setCameraActive(false);
}

void AppController::setCameraActive(bool active)
{
    if (m_cameraActive == active)
        return;
    m_cameraActive = active;
    emit cameraActiveChanged();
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

    startKdf(newPassword.toUtf8(), meta.salt, meta.kdf,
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
        // The guard may be held by another instance; refresh the displayed
        // holder before reporting the failure.
        emit writableLockInfoChanged();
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
        emit writableLockInfoChanged();
        setError(error);
        return false;
    }
    setWritableState(true);
    return true;
}

void AppController::setAutoLock(bool enabled)
{
    if (m_autoLockEnabled == enabled)
        return;
    m_autoLockEnabled = enabled;
    saveSettings();
    if (enabled)
        restartAutoLockTimer();
    else
        m_autoLockTimer->stop();
    emit autoLockChanged();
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
    emit writableLockInfoChanged();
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

namespace {
// Decoding a full-resolution camera frame (1552x1552 on a recent MacBook) costs
// ~130 ms with ZXing, far more than the 33 ms between frames. Cap the size we
// decode and rate-limit how often we start a decode; QR codes stay readable
// well below this, and both keep the camera preview smooth.
constexpr int kMaxScanEdge = 800;
constexpr qint64 kMinDecodeIntervalMs = 80;
} // namespace

void AppController::onFrame(const QVideoFrame &frame)
{
    if (!m_cameraActive || m_qrScanning || !frame.isValid())
        return;

    const QImage image = frame.toImage();
    if (image.isNull())
        return;

    // Never queue frames while a decode is in flight; just remember the newest
    // one. Otherwise the backlog grows without bound and the UI freezes.
    if (m_decodeWatcher->isRunning()) {
        m_pendingFrame = image;
        return;
    }

    if (m_lastDecode.isValid() && m_lastDecode.elapsed() < kMinDecodeIntervalMs)
        return;

    startDecode(image);
}

void AppController::startDecode(const QImage &image)
{
    m_pendingFrame = QImage();
    m_lastDecode.start();

    // Decoding runs on a worker thread: doing it here would block the GUI
    // thread and the video preview would never paint.
    m_decodeWatcher->setFuture(QtConcurrent::run([image]() {
        QImage scan = image;
        if (scan.width() > kMaxScanEdge || scan.height() > kMaxScanEdge) {
            scan = scan.scaled(kMaxScanEdge, kMaxScanEdge,
                               Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        return makeSecretString(QrDecoder::decode(scan));
    }));
}

void AppController::onDecodeFinished()
{
    const QSharedPointer<QString> uri = m_decodeWatcher->result();
    if (!uri)
        return;

    if (!m_cameraActive || m_qrScanning) {
        Secure::clear(*uri);
        return;
    }

    if (!uri->isEmpty()) {
        m_qrScanning = true;

        // Stop the camera from the event loop rather than from inside this
        // signal handler: tearing down the capture session while its own
        // callbacks are still unwinding has crashed the ffmpeg plugin before.
        QMetaObject::invokeMethod(this, [this, uri]() mutable {
            stopCamera();
            emit qrScanned(*uri);
            importUri(*uri);
            Secure::clear(*uri);
        }, Qt::QueuedConnection);
        return;
    }

    Secure::clear(*uri);
    if (!m_pendingFrame.isNull())
        startDecode(m_pendingFrame);
}

void AppController::setExternalUiOpen(bool open)
{
    m_externalUiOpen = open;
}

void AppController::onApplicationStateChanged(Qt::ApplicationState state)
{
    if (state == Qt::ApplicationActive) {
        // A system picker or prompt that we launched has returned.
        m_externalUiOpen = false;
        m_permissionRequestPending = false;
        restartAutoLockTimer();
        return;
    }

    if (state == Qt::ApplicationInactive) {
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
        // Another window or a system dialog is on top of us. This is normally
        // the app going away (app switcher, incoming call), so lock right away.
        // Our own camera permission prompt and file picker also just pause the
        // app, but they are flagged so they don't drop the user out of the
        // add/import flow.
        if (!m_permissionRequestPending && !m_externalUiOpen)
            lockAndClear();
#endif
        return;
    }

    // ApplicationSuspended or ApplicationHidden. When we launched a system
    // file picker the app is only behind it: clear the clipboard but keep the
    // vault key so the picked file can still be imported when we return.
    if (m_externalUiOpen) {
        m_clipboard->clearNow();
        return;
    }

    // The app is no longer in the foreground, so drop the vault key too.
    lockAndClear();
}

bool AppController::eventFilter(QObject *watched, QEvent *event)
{
    if (m_autoLockTimer && m_autoLockEnabled && m_vault.isUnlocked()) {
        switch (event->type()) {
        case QEvent::KeyPress:
        case QEvent::KeyRelease:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove:
        case QEvent::Wheel:
        case QEvent::HoverMove:
        case QEvent::TouchBegin:
        case QEvent::TouchUpdate:
        case QEvent::TouchEnd:
        case QEvent::TabletPress:
        case QEvent::TabletMove:
        case QEvent::TabletRelease:
            m_autoLockTimer->start();
            break;
        default:
            break;
        }
    }
    return QObject::eventFilter(watched, event);
}

void AppController::onAutoLockTimeout()
{
    if (!m_autoLockEnabled || !m_vault.isUnlocked())
        return;

    // A system file picker or permission prompt keeps the vault key alive; the
    // user is still in the middle of an operation even if no app event arrives.
    if (m_externalUiOpen || m_permissionRequestPending) {
        restartAutoLockTimer();
        return;
    }

    if (platformSupportsMinimize()) {
        // Minimizing also reaches AppController::backgrounded() through the
        // window's visibility handler, but lock directly as well so the vault
        // is protected even if the window manager ignores the request.
        emit minimizeRequested();
    }
    lockAndClear();
}

void AppController::restartAutoLockTimer()
{
    if (!m_autoLockEnabled || !m_vault.isUnlocked()) {
        m_autoLockTimer->stop();
        return;
    }
    m_autoLockTimer->start();
}

void AppController::loadSettings()
{
    QSettings settings = makeSettings();
    m_vaultPath = settings.value(QStringLiteral("vault/path")).toString();
    // If the remembered vault no longer exists, forget it so the user gets
    // the vault-location screen instead of being dropped into "create vault"
    // at a stale path.
    if (!m_vaultPath.isEmpty() && !VaultStore::vaultExists(m_vaultPath)) {
        m_vaultPath.clear();
        settings.remove(QStringLiteral("vault/path"));
    }
    m_autoLockEnabled = settings.value(QStringLiteral("security/autoLock"), true).toBool();
}

void AppController::saveSettings()
{
    QSettings settings = makeSettings();
    if (m_vaultPath.isEmpty())
        settings.remove(QStringLiteral("vault/path"));
    else
        settings.setValue(QStringLiteral("vault/path"), m_vaultPath);
    settings.setValue(QStringLiteral("security/autoLock"), m_autoLockEnabled);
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

void AppController::startKdf(QByteArray password, const QByteArray &salt,
                             const KdfParams &params,
                             std::function<void(const QByteArray &)> callback)
{
    auto error = std::make_shared<QString>();
    auto *watcher = new QFutureWatcher<QSharedPointer<QByteArray>>(this);
    const quint64 generation = m_lockGeneration;

    connect(watcher, &QFutureWatcher<QSharedPointer<QByteArray>>::finished, this,
            [this, watcher, error, callback, generation]() {
        const QSharedPointer<QByteArray> key = watcher->result();
        watcher->deleteLater();

        if (generation != m_lockGeneration) {
            // The vault was locked while the KDF was running; the derived key
            // must not survive in the watcher's stored result.
            if (key)
                Secure::clear(*key);
            setBusy(false);
            return;
        }

        if (!key || key->isEmpty()) {
            if (!error->isEmpty())
                setError(*error);
            else
                setError(QStringLiteral("Unable to derive vault key"));
        }
        if (key)
            callback(*key);
        if (key)
            Secure::clear(*key);
    });

    watcher->setFuture(QtConcurrent::run(
        [password = std::move(password), salt, params, error]() mutable {
            QByteArray key = Kdf::derive(password, salt, params, error.get());
            Secure::clear(password);
            return makeSecretBytes(std::move(key));
        }));
}

void AppController::lockAndClear()
{
    ++m_lockGeneration;
    m_clipboard->clearNow();
    if (m_vault.isUnlocked())
        lock();
}
