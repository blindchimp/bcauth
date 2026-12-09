#include "app/AccountModel.h"

#include "core/Otp.h"
#include "core/Secure.h"

AccountModel::AccountModel(QObject *parent)
    : QAbstractListModel(parent)
{
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &AccountModel::tick);
}

AccountModel::~AccountModel()
{
    clearCodeCache();
    for (Account &account : m_accounts)
        account.clearSecret();
}

int AccountModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return m_accounts.size();
}

QVariant AccountModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_accounts.size())
        return {};

    const Account &account = m_accounts.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return account.name;
    case AccountIdRole:
        return account.id;
    case IssuerRole:
        return account.issuer;
    case NameRole:
        return account.name;
    case CodeRole:
        return codeFor(account);
    case SecondsRemainingRole:
        return account.type == OtpType::Hotp ? -1 : Otp::secondsRemaining(account.period);
    case PeriodRole:
        return account.period;
    case HotpRole:
        return account.type == OtpType::Hotp;
    case CounterRole:
        return QVariant::fromValue<qulonglong>(account.counter);
    case AlgorithmRole:
        return otpAlgorithmName(account.algorithm);
    case ErrorRole:
        return QString();
    }
    return {};
}

QHash<int, QByteArray> AccountModel::roleNames() const
{
    return {
        { AccountIdRole, "accountId" },
        { IssuerRole, "issuer" },
        { NameRole, "name" },
        { CodeRole, "code" },
        { SecondsRemainingRole, "secondsRemaining" },
        { PeriodRole, "period" },
        { HotpRole, "hotp" },
        { CounterRole, "counter" },
        { AlgorithmRole, "algorithm" },
        { ErrorRole, "error" },
    };
}

void AccountModel::setAccounts(const QList<Account> &accounts)
{
    beginResetModel();
    m_accounts = accounts;
    clearCodeCache();
    endResetModel();

    if (m_accounts.isEmpty())
        m_timer.stop();
    else
        m_timer.start();
}

void AccountModel::clear()
{
    m_timer.stop();
    beginResetModel();
    for (Account &account : m_accounts)
        account.clearSecret();
    m_accounts.clear();
    clearCodeCache();
    endResetModel();
}

void AccountModel::clearCodeCache()
{
    for (auto it = m_codeCache.begin(); it != m_codeCache.end(); ++it)
        Secure::clear(it->second);
    m_codeCache.clear();
}

QString AccountModel::codeForId(const QString &id) const
{
    for (const Account &account : m_accounts) {
        if (account.id == id)
            return codeFor(account);
    }
    return {};
}

int AccountModel::secondsRemaining(const QString &id) const
{
    for (const Account &account : m_accounts) {
        if (account.id == id) {
            return account.type == OtpType::Hotp
                ? -1
                : Otp::secondsRemaining(account.period);
        }
    }
    return 0;
}

void AccountModel::tick()
{
    if (m_accounts.isEmpty())
        return;
    emit dataChanged(index(0), index(m_accounts.size() - 1),
                     { CodeRole, SecondsRemainingRole });
}

QString AccountModel::codeFor(const Account &account) const
{
    if (account.secret.isEmpty())
        return {};

    const quint64 counter = account.type == OtpType::Hotp
        ? account.counter
        : Otp::timeCounter(account.period);

    const auto cached = m_codeCache.constFind(account.id);
    if (cached != m_codeCache.constEnd() && cached->first == counter)
        return cached->second;

    const QString code = account.type == OtpType::Hotp
        ? Otp::hotp(account.secret, counter, account.algorithm, account.digits)
        : Otp::totp(account.secret, account.algorithm, account.digits, account.period);

    auto existing = m_codeCache.find(account.id);
    if (existing != m_codeCache.end())
        Secure::clear(existing->second);
    m_codeCache.insert(account.id, qMakePair(counter, code));
    return code;
}
