#include "app/ClipboardGuard.h"

#include <QClipboard>
#include <QGuiApplication>

ClipboardGuard::ClipboardGuard(QObject *parent)
    : QObject(parent)
    , m_clipboard(QGuiApplication::clipboard())
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &ClipboardGuard::clearNow);
}

void ClipboardGuard::copy(const QString &text, int timeoutMs)
{
    if (!m_clipboard || text.isEmpty())
        return;

    m_clipboard->setText(text, QClipboard::Clipboard);
    m_timer.start(timeoutMs > 0 ? timeoutMs : 30000);
    emit copied();
}

void ClipboardGuard::clearNow()
{
    m_timer.stop();
    if (m_clipboard)
        m_clipboard->clear(QClipboard::Clipboard);
}
