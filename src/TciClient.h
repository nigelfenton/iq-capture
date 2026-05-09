#pragma once

// TciClient — TCI WebSocket client for IQ Capture.
//
// Mostly mirrors TciMonitor's TciClient — text messages come in via
// rawTextReceived(), commands go out via send().  Two extensions specific
// to this tool:
//
//   1.  binaryFrameReceived(const QByteArray&) — fired for every binary
//       WebSocket frame.  IQ samples in TCI arrive as binary frames; the
//       exact format is implementation-dependent (AetherSDR / ExpertSDR2
//       / SunSDR each have their own framing on top of the TCI text
//       protocol), so we just hand the raw bytes to whoever's recording
//       and let them parse.
//
//   2.  Tracks a small bit of state — current VFO/mode and the iq sample
//       rate the server reported — so the UI can show useful values
//       without re-implementing the parser.
//
// Auto-reconnect with exponential backoff (1, 2, 5, 10, 30 s) until the
// caller explicitly disconnects.

#include <QObject>
#include <QString>
#include <QUrl>

class QWebSocket;
class QTimer;

namespace IqCap {

class TciClient : public QObject {
    Q_OBJECT
public:
    explicit TciClient(QObject* parent = nullptr);
    ~TciClient() override;

    void connectToServer(const QString& host, quint16 port);
    void disconnectFromServer();

    void send(const QString& cmd);

    bool    connected()      const { return m_connected; }
    QUrl    currentUrl()     const { return m_url; }
    QString lastError()      const { return m_lastError; }

    qint64  vfoHz()          const { return m_vfoHz; }
    QString mode()           const { return m_mode; }
    int     iqSampleRate()   const { return m_iqSampleRate; }
    int     receiverCount()  const { return m_receiverCount; }

signals:
    void connectionChanged(bool connected);
    void rawTextReceived(const QString& line);
    void binaryFrameReceived(const QByteArray& payload);
    void errorTextReceived(const QString& text);

    // Convenience signals derived from parsed text events.
    void vfoChanged(int receiver, int vfo, qint64 hz);
    void modeChanged(int receiver, const QString& mode);
    void iqSampleRateChanged(int rateHz);

private slots:
    void onConnected();
    void onDisconnected();
    void onTextMessage(const QString& message);
    void onBinaryMessage(const QByteArray& payload);
    void onErrorOccurred();
    void onReconnectTimeout();

private:
    void scheduleReconnect();
    void cancelReconnect();
    void setConnected(bool c);
    void parseTextLine(const QString& line);

    QWebSocket* m_socket{nullptr};
    QTimer*     m_reconnectTimer{nullptr};

    QUrl    m_url;
    bool    m_userInitiatedDisconnect{false};
    bool    m_connected{false};
    int     m_reconnectAttempts{0};
    QString m_lastError;

    // Cached state from parsed text events (RX 0 / VFO 0 only).
    qint64  m_vfoHz{0};
    QString m_mode;
    int     m_iqSampleRate{0};
    int     m_receiverCount{0};
};

} // namespace IqCap
