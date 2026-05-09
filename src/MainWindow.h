#pragma once

// MainWindow — IQ Capture's only window.
//
// Layout:
//   • Top connect bar  — host + port + [Connect]/[Disconnect] + status
//   • Splitter:
//       Left  — recording controls + live state from the TCI server
//       Right — file list of past recordings + replay/export/delete
//   • Bottom — status bar with byte/sample counters
//
// State is held in MainWindow rather than a separate model class — the
// app is small and a single-window model keeps things readable.

#include <QMainWindow>
#include <QString>
#include <QDateTime>
#include <QFile>

#include "IqRecording.h"

class QLineEdit;
class QSpinBox;
class QComboBox;
class QPushButton;
class QCheckBox;
class QLabel;
class QProgressBar;
class QTableWidget;
class QGroupBox;
class QTimer;
class QMediaPlayer;
class QAudioOutput;
class QPlainTextEdit;

namespace IqCap {

class TciClient;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

private slots:
    void onConnectClicked();
    void onDisconnectClicked();
    void onConnectionChanged(bool connected);
    void onErrorText(const QString& text);

    void onVfoChanged(int rx, int vfo, qint64 hz);
    void onModeChanged(int rx, const QString& mode);
    void onIqSampleRateChanged(int rate);
    void onBinaryFrame(const QByteArray& payload);

    void onRecordClicked();
    void onFreeRunToggled(bool on);
    void onRecordTimerTick();

    void onRefreshList();
    void onReplayClicked();
    void onExportClicked();
    void onDeleteClicked();
    void onRecordingSelectionChanged();
    void onMeterDecayTick();
    void onRawTextReceived(const QString& line);
    void onSendRawClicked();
    void onClearLogClicked();

private:
    void buildUI();
    QGroupBox* buildSourceGroup();
    QGroupBox* buildCaptureGroup();
    QGroupBox* buildLiveStateGroup();
    QWidget*   buildRightPanel();

    void setRecordingState(bool recording);
    void startRecording();
    void stopRecording();
    void refreshLiveLabels();
    void scanRecordingsDirectory();
    QString recordingsDir() const;

    // Decode an incoming TCI binary frame: returns true if it was a valid
    // IQ frame (type=0, channels=2). On success populates samples and rate.
    bool parseIqFrame(const QByteArray& payload,
                      const float*& samplesOut,
                      int& iqPairsOut,
                      int& sampleRateOut) const;

    void updateLevelMeter(const float* samples, int iqPairs);

    // WAV writer — minimal float32 stereo (I/Q) RIFF format.
    bool wavOpen(const QString& path, int sampleRate);
    void wavAppend(const float* samples, int iqPairs);
    void wavClose();

    TciClient* m_tci{nullptr};

    // Connect bar
    QLineEdit*   m_hostEdit{};
    QSpinBox*    m_portSpin{};
    QPushButton* m_connectBtn{};
    QPushButton* m_disconnectBtn{};
    QLabel*      m_statusDot{};
    QLabel*      m_statusText{};

    // Source
    QComboBox* m_receiverCombo{};
    QComboBox* m_channelCombo{};

    // Capture controls
    QSpinBox*     m_durationSpin{};
    QCheckBox*    m_freeRunCheck{};
    QPushButton*  m_recordBtn{};
    QProgressBar* m_progress{};

    // Live state labels
    QLabel* m_vfoLabel{};
    QLabel* m_modeLabel{};
    QLabel* m_rateLabel{};
    QLabel* m_bytesLabel{};

    // Signal level meter — magnitude from |I+jQ| of incoming IQ frames.
    QProgressBar* m_levelMeter{};
    QLabel*       m_levelDb{};        // numeric dB readout next to the bar
    float         m_peakHold{0.f};    // peak-hold value, decays each tick
    QTimer*       m_meterDecayTimer{nullptr};

    // Right panel — recordings list
    QTableWidget* m_recTable{};
    QPushButton*  m_refreshBtn{};
    QPushButton*  m_replayBtn{};
    QPushButton*  m_exportBtn{};
    QPushButton*  m_deleteBtn{};

    // Status bar counters
    QLabel* m_sbConn{};
    QLabel* m_sbBytes{};
    QLabel* m_sbFrames{};

    // TCI traffic log — diagnostic aid for protocol debugging.
    QPlainTextEdit* m_tciLog{};
    QLineEdit*      m_sendEdit{};
    QPushButton*    m_sendBtn{};
    QPushButton*    m_clearLogBtn{};
    QLineEdit*      m_filterEdit{};       // comma-separated prefixes to hide

    void appendLogLine(const QString& dir, const QString& line);
    void sendAndLog(const QString& cmd);   // wrapper that logs outgoing
    bool isFilteredOut(const QString& line) const;

    // Recording state
    bool        m_recording{false};
    QDateTime   m_recordStartedAt;
    qint64      m_bytesCaptured{0};
    qint64      m_framesCaptured{0};
    qint64      m_iqSamplesWritten{0};   // count of I/Q pairs written to WAV
    QTimer*     m_recordTimer{nullptr};  // ticks ~10 Hz to update progress / time-out
    IqRecording m_currentRecording;
    QFile       m_wavFile;
    int         m_wavSampleRate{0};      // captured from the first IQ frame
    qint64      m_wavDataChunkPos{0};    // file offset of the WAV "data" size word

    // Replay
    QMediaPlayer* m_player{nullptr};
    QAudioOutput* m_audioOut{nullptr};
};

} // namespace IqCap
