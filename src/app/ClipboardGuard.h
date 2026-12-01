#pragma once

#include <QObject>
#include <QTimer>

class QClipboard;

class ClipboardGuard : public QObject {
    Q_OBJECT

public:
    explicit ClipboardGuard(QObject *parent = nullptr);

    void copy(const QString &text, int timeoutMs = 30000);
    void clearNow();

signals:
    void copied();

private:
    QClipboard *m_clipboard = nullptr;
    QTimer m_timer;
};
