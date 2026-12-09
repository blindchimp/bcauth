#pragma once

#include "core/Types.h"

#include <QAbstractListModel>
#include <QHash>
#include <QList>
#include <QTimer>

class AccountModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        AccountIdRole = Qt::UserRole + 1,
        IssuerRole,
        NameRole,
        CodeRole,
        SecondsRemainingRole,
        PeriodRole,
        HotpRole,
        CounterRole,
        AlgorithmRole,
        ErrorRole,
    };
    Q_ENUM(Role)

    explicit AccountModel(QObject *parent = nullptr);
    ~AccountModel() override;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setAccounts(const QList<Account> &accounts);
    void clear();

    Q_INVOKABLE QString codeForId(const QString &id) const;
    Q_INVOKABLE int secondsRemaining(const QString &id) const;

private slots:
    void tick();

private:
    QString codeFor(const Account &account) const;
    void clearCodeCache();

    QList<Account> m_accounts;
    QTimer m_timer;
    mutable QHash<QString, QPair<quint64, QString>> m_codeCache;
};
