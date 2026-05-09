#include "TciClient.h"

#include <QWebSocket>
#include <QTimer>
#include <QStringList>

namespace IqCap {

namespace {
constexpr int kBackoff[] = { 1, 2, 5, 10, 30 };
int backoffSeconds(int attempt) {
    const int n = static_cast<int>(sizeof(kBackoff) / sizeof(kBackoff[0]));
    if (attempt < 0) attempt = 0;
    return kBackoff[attempt < n ? attempt : n - 1];
}
} // namespace

TciClient::TciClient(QObject* parent)
    : QObject(parent),
      m_socket(new QWebSocket(QString{}, QWebSocketProtocol::VersionLatest, this)),
      m_reconnectTimer(new QTimer(this))
{
    m_reconnectTimer->setSingleShot(true);

    connect(m_socket, &QWebSocket::connected,             this, &TciClient::onConnected);
    connect(m_socket, &QWebSocket::disconnected,          this, &TciClient::onDisconnected);
    connect(m_socket, &QWebSocket::textMessageReceived,   this, &TciClient::onTextMessage);
    connect(m_socket, &QWebSocket::binaryMessageReceived, this, &TciClient::onBinaryMessage);
    connect(m_socket, &QWebSocket::errorOccurred,         this, &TciClient::onErrorOccurred);

    connect(m_reconnectTimer, &QTimer::timeout, this, &TciClient::onReconnectTimeout);
}

TciClient::~TciClient()
{
    cancelReconnect();
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket->abort();
    }
}

void TciClient::connectToServer(const QString& host, quint16 port)
{
    m_userInitiatedDisconnect = false;
    m_reconnectAttempts = 0;

    QUrl url;
    url.setScheme("ws");
    url.setHost(host);
    url.setPort(port);
    m_url = url;

    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->abort();
    }
    m_socket->open(m_url);
}

void TciClient::disconnectFromServer()
{
    m_userInitiatedDisconnect = true;
    cancelReconnect();
    if (m_socket && m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->close();
    }
    setConnected(false);
}

void TciClient::send(const QString& cmd)
{
    if (m_socket && m_socket->state() == QAbstractSocket::ConnectedState) {
        m_socket->sendTextMessage(cmd);
    }
}

void TciClient::onConnected()
{
    m_reconnectAttempts = 0;
    setConnected(true);
    // Ask the server to start streaming events.  Servers ignore unknown
    // commands so this is safe across TCI dialects.
    send("start;");
}

void TciClient::onDisconnected()
{
    setConnected(false);
    if (!m_userInitiatedDisconnect) scheduleReconnect();
}

void TciClient::onErrorOccurred()
{
    if (m_socket) {
        m_lastError = m_socket->errorString();
        emit errorTextReceived(m_lastError);
    }
}

void TciClient::onTextMessage(const QString& message)
{
    // Servers may concatenate multiple commands per frame separated by ';'.
    const QStringList lines = message.split(';', Qt::SkipEmptyParts);
    for (const QString& raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        emit rawTextReceived(line);
        parseTextLine(line);
    }
}

void TciClient::onBinaryMessage(const QByteArray& payload)
{
    // Hand the raw bytes upstream — the recorder is the only consumer
    // that cares, and parsing the IQ frame format belongs there.
    emit binaryFrameReceived(payload);
}

void TciClient::parseTextLine(const QString& line)
{
    const int colon = line.indexOf(':');
    if (colon < 0) return;
    const QString cmd  = line.left(colon).trimmed().toLower();
    const QStringList args = line.mid(colon + 1).split(',', Qt::KeepEmptyParts);

    if (cmd == "vfo" && args.size() >= 3) {
        const int rx  = args[0].trimmed().toInt();
        const int vfo = args[1].trimmed().toInt();
        const qint64 hz = args[2].trimmed().toLongLong();
        if (rx == 0 && vfo == 0) m_vfoHz = hz;
        emit vfoChanged(rx, vfo, hz);
    } else if ((cmd == "mode" || cmd == "modulation") && args.size() >= 2) {
        const int rx = args[0].trimmed().toInt();
        const QString m = args[1].trimmed().toUpper();
        if (rx == 0) m_mode = m;
        emit modeChanged(rx, m);
    } else if (cmd == "iq_samplerate" && !args.isEmpty()) {
        m_iqSampleRate = args[0].trimmed().toInt();
        emit iqSampleRateChanged(m_iqSampleRate);
    } else if (cmd == "receivers_count" && !args.isEmpty()) {
        m_receiverCount = args[0].trimmed().toInt();
    }
}

void TciClient::scheduleReconnect()
{
    if (m_userInitiatedDisconnect) return;
    const int secs = backoffSeconds(m_reconnectAttempts);
    ++m_reconnectAttempts;
    m_reconnectTimer->start(secs * 1000);
}

void TciClient::cancelReconnect()
{
    if (m_reconnectTimer) m_reconnectTimer->stop();
}

void TciClient::onReconnectTimeout()
{
    if (m_userInitiatedDisconnect || m_url.isEmpty()) return;
    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->abort();
    }
    m_socket->open(m_url);
}

void TciClient::setConnected(bool c)
{
    if (m_connected == c) return;
    m_connected = c;
    emit connectionChanged(c);
}

} // namespace IqCap
