#include "MainWindow.h"

#include "TciClient.h"

#include <QApplication>
#include <QAudioOutput>
#include <QCheckBox>
#include <QComboBox>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace IqCap {

namespace {

constexpr const char* kStatusOnline =
    "QLabel { color: #4cff7c; font-size: 14px; }";
constexpr const char* kStatusOffline =
    "QLabel { color: #6b8099; font-size: 14px; }";
constexpr const char* kStatusRecording =
    "QLabel { color: #ff5050; font-size: 14px; }";

constexpr const char* kBigValueStyle =
    "QLabel { color: #ffd400; font-size: 18px; font-weight: bold; "
    "font-family: Consolas, 'Cascadia Mono', monospace; }";

constexpr const char* kCaptionStyle =
    "QLabel { color: #6b8099; font-size: 9px; font-weight: bold; "
    "letter-spacing: 0.08em; }";

constexpr const char* kRecordIdleStyle =
    "QPushButton { background: #0f1e30; border: 1px solid #1c2a40; "
    "color: #ff5050; font-weight: bold; padding: 10px 24px; font-size: 14px; "
    "border-radius: 4px; }"
    "QPushButton:hover { border: 1px solid #ff5050; }";

constexpr const char* kRecordActiveStyle =
    "QPushButton { background: #2a0a0a; border: 1px solid #ff5050; "
    "color: #ff5050; font-weight: bold; padding: 10px 24px; font-size: 14px; "
    "border-radius: 4px; }"
    "QPushButton:hover { background: #3a0a0a; }";

// TCI binary stream header — 16 × uint32 = 64 bytes — matches AetherSDR's
// TciAudioHeader (which is also used for IQ; type field disambiguates).
// Documented in AetherSDR/src/core/TciServer.cpp.
struct TciBinaryHeader {
    quint32 receiver;     // TRX number
    quint32 sampleRate;   // Hz
    quint32 format;       // 0=int16, 1=int24, 2=int32, 3=float32
    quint32 codec;        // 0 (uncompressed)
    quint32 crc;          // 0 (unused)
    quint32 length;       // total real samples in payload (e.g. 2*iqPairs for IQ)
    quint32 type;         // 0=IQ, 1=RX_AUDIO, 2=TX_AUDIO, 3=TX_CHRONO
    quint32 channels;     // 1 or 2
    quint32 reserved[8];
};
static_assert(sizeof(TciBinaryHeader) == 64, "TCI binary header must be 64 bytes");

QString hzToMhzString(qint64 hz)
{
    if (hz == 0) return "—";
    return QString::number(hz / 1.0e6, 'f', 6) + " MHz";
}

QString humanBytes(qint64 b)
{
    if (b < 1024)              return QString::number(b) + " B";
    if (b < 1024LL * 1024)     return QString::number(b / 1024.0, 'f', 1) + " KB";
    if (b < 1024LL * 1024 * 1024) return QString::number(b / (1024.0 * 1024), 'f', 1) + " MB";
    return QString::number(b / (1024.0 * 1024 * 1024), 'f', 2) + " GB";
}

} // namespace

// ─────────────────────────────────────────────────────────────────────────

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent),
      m_tci(new TciClient(this)),
      m_recordTimer(new QTimer(this)),
      m_meterDecayTimer(new QTimer(this)),
      m_player(new QMediaPlayer(this)),
      m_audioOut(new QAudioOutput(this))
{
    setWindowTitle("IQ Capture");
    resize(1100, 680);

    m_player->setAudioOutput(m_audioOut);
    m_recordTimer->setInterval(100);                 // 10 Hz progress / timeout
    connect(m_recordTimer, &QTimer::timeout,
            this, &MainWindow::onRecordTimerTick);

    m_meterDecayTimer->setInterval(50);              // 20 Hz meter refresh
    connect(m_meterDecayTimer, &QTimer::timeout,
            this, &MainWindow::onMeterDecayTick);
    m_meterDecayTimer->start();

    buildUI();

    connect(m_tci, &TciClient::connectionChanged,    this, &MainWindow::onConnectionChanged);
    connect(m_tci, &TciClient::errorTextReceived,    this, &MainWindow::onErrorText);
    connect(m_tci, &TciClient::vfoChanged,           this, &MainWindow::onVfoChanged);
    connect(m_tci, &TciClient::modeChanged,          this, &MainWindow::onModeChanged);
    connect(m_tci, &TciClient::iqSampleRateChanged,  this, &MainWindow::onIqSampleRateChanged);
    connect(m_tci, &TciClient::binaryFrameReceived,  this, &MainWindow::onBinaryFrame);
    connect(m_tci, &TciClient::rawTextReceived,      this, &MainWindow::onRawTextReceived);

    refreshLiveLabels();
    scanRecordingsDirectory();
}

MainWindow::~MainWindow() = default;

// ── UI ────────────────────────────────────────────────────────────────────

void MainWindow::buildUI()
{
    auto* central = new QWidget;
    setCentralWidget(central);
    auto* main = new QVBoxLayout(central);
    main->setContentsMargins(8, 6, 8, 6);
    main->setSpacing(6);

    // ── Connect bar ───────────────────────────────────────────────────
    {
        auto* row = new QHBoxLayout;
        row->setSpacing(6);

        auto* lh = new QLabel("HOST"); lh->setStyleSheet(kCaptionStyle);
        m_hostEdit = new QLineEdit("127.0.0.1");
        m_hostEdit->setMinimumWidth(160);

        auto* lp = new QLabel("PORT"); lp->setStyleSheet(kCaptionStyle);
        m_portSpin = new QSpinBox;
        m_portSpin->setRange(1, 65535);
        m_portSpin->setValue(40001);   // AetherSDR's TCI default

        m_connectBtn    = new QPushButton("Connect");
        m_disconnectBtn = new QPushButton("Disconnect");
        m_disconnectBtn->setEnabled(false);
        connect(m_connectBtn,    &QPushButton::clicked, this, &MainWindow::onConnectClicked);
        connect(m_disconnectBtn, &QPushButton::clicked, this, &MainWindow::onDisconnectClicked);

        m_statusDot  = new QLabel("●");
        m_statusDot->setStyleSheet(kStatusOffline);
        m_statusText = new QLabel("Offline");
        m_statusText->setStyleSheet(kCaptionStyle);
        m_statusText->setMinimumWidth(80);

        row->addWidget(lh);
        row->addWidget(m_hostEdit);
        row->addSpacing(8);
        row->addWidget(lp);
        row->addWidget(m_portSpin);
        row->addSpacing(8);
        row->addWidget(m_connectBtn);
        row->addWidget(m_disconnectBtn);
        row->addStretch();
        row->addWidget(m_statusDot);
        row->addWidget(m_statusText);
        main->addLayout(row);
    }

    // ── Splitter: left controls | right file list ─────────────────────
    auto* split = new QSplitter(Qt::Horizontal);

    {
        auto* left = new QWidget;
        auto* lv = new QVBoxLayout(left);
        lv->setContentsMargins(4, 4, 4, 4);
        lv->setSpacing(8);

        lv->addWidget(buildSourceGroup());
        lv->addWidget(buildCaptureGroup());
        lv->addWidget(buildLiveStateGroup());
        lv->addStretch();
        split->addWidget(left);
    }

    split->addWidget(buildRightPanel());
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 3);
    main->addWidget(split, 1);

    // ── TCI traffic log ───────────────────────────────────────────────
    {
        auto* g = new QGroupBox("TCI TRAFFIC");
        auto* col = new QVBoxLayout(g);
        col->setSpacing(4);

        // Filter row — hide noisy events by prefix (defaults to s-meter spam).
        {
            auto* row = new QHBoxLayout;
            auto* l = new QLabel("Hide prefixes:");
            l->setStyleSheet(kCaptionStyle);
            m_filterEdit = new QLineEdit("rx_smeter,rx_sensors,tx_sensors");
            m_filterEdit->setToolTip(
                "Comma-separated command-name prefixes to hide from the log.\n"
                "e.g. 'rx_smeter,vfo' will hide all rx_smeter:* and vfo:* events.");
            row->addWidget(l);
            row->addWidget(m_filterEdit, 1);
            col->addLayout(row);
        }

        m_tciLog = new QPlainTextEdit;
        m_tciLog->setReadOnly(true);
        m_tciLog->setMaximumBlockCount(500);
        m_tciLog->setFixedHeight(120);
        m_tciLog->setStyleSheet(
            "QPlainTextEdit { background-color: #050a14; color: #dde6f0; "
            "border: 1px solid #1c2a40; "
            "font-family: Consolas, 'Cascadia Mono', monospace; font-size: 11px; }");
        col->addWidget(m_tciLog);

        auto* row = new QHBoxLayout;
        m_sendEdit = new QLineEdit;
        m_sendEdit->setPlaceholderText("Send raw TCI command (e.g. iq_start:0;)");
        m_sendBtn  = new QPushButton("Send");
        m_clearLogBtn = new QPushButton("Clear");
        connect(m_sendBtn,     &QPushButton::clicked,    this, &MainWindow::onSendRawClicked);
        connect(m_sendEdit,    &QLineEdit::returnPressed, this, &MainWindow::onSendRawClicked);
        connect(m_clearLogBtn, &QPushButton::clicked,    this, &MainWindow::onClearLogClicked);
        row->addWidget(m_sendEdit, 1);
        row->addWidget(m_sendBtn);
        row->addWidget(m_clearLogBtn);
        col->addLayout(row);

        main->addWidget(g);
    }

    // ── Status bar counters ───────────────────────────────────────────
    m_sbConn   = new QLabel("Disconnected");
    m_sbBytes  = new QLabel("0 B");
    m_sbFrames = new QLabel("0 frames");
    statusBar()->addPermanentWidget(m_sbConn);
    statusBar()->addPermanentWidget(m_sbBytes);
    statusBar()->addPermanentWidget(m_sbFrames);
}

// ── TCI log helpers ─────────────────────────────────────────────────────

void MainWindow::appendLogLine(const QString& dir, const QString& line)
{
    if (!m_tciLog) return;

    // Drop incoming lines matching the user's hide-prefix list.  Outgoing
    // lines (>>) and our own diagnostics always show.
    if (dir == "<<" && isFilteredOut(line)) return;

    const QString ts = QDateTime::currentDateTime().toString("HH:mm:ss.zzz");
    // Color by direction: cyan in, amber out, red errors
    QString color = "#dde6f0";
    if      (dir == ">>")  color = "#ffaa00";
    else if (dir == "<<")  color = "#00d8ef";
    else if (dir == "!!")  color = "#ff5050";
    else if (dir == "BIN") color = "#4cff7c";
    m_tciLog->appendHtml(QString(
        "<span style='color:#6b8099'>%1</span> "
        "<span style='color:%2'>%3 %4</span>")
        .arg(ts, color, dir.toHtmlEscaped(), line.toHtmlEscaped()));
}

bool MainWindow::isFilteredOut(const QString& line) const
{
    if (!m_filterEdit) return false;
    const QString text = m_filterEdit->text().trimmed();
    if (text.isEmpty()) return false;
    // Get the command prefix (text before first colon).
    const int colon = line.indexOf(':');
    const QString cmd = (colon < 0 ? line : line.left(colon)).trimmed();
    for (const QString& raw : text.split(',', Qt::SkipEmptyParts)) {
        const QString prefix = raw.trimmed();
        if (!prefix.isEmpty() && cmd.startsWith(prefix, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

void MainWindow::sendAndLog(const QString& cmd)
{
    appendLogLine(">>", cmd);
    m_tci->send(cmd);
}

void MainWindow::onRawTextReceived(const QString& line)
{
    appendLogLine("<<", line);
}

void MainWindow::onSendRawClicked()
{
    const QString cmd = m_sendEdit->text().trimmed();
    if (cmd.isEmpty()) return;
    sendAndLog(cmd.endsWith(';') ? cmd : cmd + ";");
    m_sendEdit->clear();
}

void MainWindow::onClearLogClicked()
{
    if (m_tciLog) m_tciLog->clear();
}

QGroupBox* MainWindow::buildSourceGroup()
{
    auto* g = new QGroupBox("SOURCE");
    auto* lay = new QHBoxLayout(g);
    lay->setSpacing(8);

    auto* lr = new QLabel("Receiver"); lr->setStyleSheet(kCaptionStyle);
    m_receiverCombo = new QComboBox;
    m_receiverCombo->addItems({"0", "1", "2", "3"});

    auto* lc = new QLabel("Channel"); lc->setStyleSheet(kCaptionStyle);
    m_channelCombo = new QComboBox;
    m_channelCombo->addItems({"0", "1"});

    lay->addWidget(lr);
    lay->addWidget(m_receiverCombo);
    lay->addSpacing(12);
    lay->addWidget(lc);
    lay->addWidget(m_channelCombo);
    lay->addStretch();
    return g;
}

QGroupBox* MainWindow::buildCaptureGroup()
{
    auto* g = new QGroupBox("CAPTURE");
    auto* col = new QVBoxLayout(g);
    col->setSpacing(8);

    {
        auto* row = new QHBoxLayout;
        auto* ld = new QLabel("Duration"); ld->setStyleSheet(kCaptionStyle);
        m_durationSpin = new QSpinBox;
        m_durationSpin->setRange(1, 3600);
        m_durationSpin->setValue(30);
        m_durationSpin->setSuffix(" s");

        m_freeRunCheck = new QCheckBox("Free run");
        connect(m_freeRunCheck, &QCheckBox::toggled,
                this, &MainWindow::onFreeRunToggled);

        row->addWidget(ld);
        row->addWidget(m_durationSpin);
        row->addSpacing(12);
        row->addWidget(m_freeRunCheck);
        row->addStretch();
        col->addLayout(row);
    }

    m_recordBtn = new QPushButton("● RECORD");
    m_recordBtn->setStyleSheet(kRecordIdleStyle);
    m_recordBtn->setEnabled(false);  // enabled when connected
    connect(m_recordBtn, &QPushButton::clicked,
            this, &MainWindow::onRecordClicked);
    col->addWidget(m_recordBtn);

    m_progress = new QProgressBar;
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_progress->setTextVisible(true);
    m_progress->setFormat("idle");
    col->addWidget(m_progress);

    return g;
}

QGroupBox* MainWindow::buildLiveStateGroup()
{
    auto* g = new QGroupBox("LIVE STATE");
    auto* grid = new QVBoxLayout(g);
    grid->setSpacing(2);

    auto addRow = [&](const QString& caption, QLabel*& valueOut) {
        auto* lc = new QLabel(caption); lc->setStyleSheet(kCaptionStyle);
        valueOut = new QLabel("—");
        valueOut->setStyleSheet(kBigValueStyle);
        grid->addWidget(lc);
        grid->addWidget(valueOut);
        grid->addSpacing(4);
    };

    addRow("VFO 0",       m_vfoLabel);
    addRow("MODE",        m_modeLabel);
    addRow("IQ SAMPLE RATE", m_rateLabel);
    addRow("BYTES THIS SESSION", m_bytesLabel);

    // Level meter — peak magnitude of incoming IQ samples (|I+jQ|), with
    // peak-hold decay.  Doubles as a "data flowing" indicator: silent
    // means no IQ frames are arriving at all.
    auto* levCap = new QLabel("LEVEL"); levCap->setStyleSheet(kCaptionStyle);
    grid->addWidget(levCap);
    auto* levRow = new QHBoxLayout;
    m_levelMeter = new QProgressBar;
    m_levelMeter->setRange(0, 1000);   // 0..1000 = -60..0 dB FS, scaled
    m_levelMeter->setValue(0);
    m_levelMeter->setTextVisible(false);
    m_levelMeter->setFixedHeight(18);
    m_levelDb = new QLabel("—");
    m_levelDb->setStyleSheet(
        "QLabel { color: #00d8ef; font-size: 11px; "
        "font-family: Consolas, 'Cascadia Mono', monospace; min-width: 60px; }");
    levRow->addWidget(m_levelMeter, 1);
    levRow->addWidget(m_levelDb);
    grid->addLayout(levRow);

    return g;
}

QWidget* MainWindow::buildRightPanel()
{
    auto* right = new QWidget;
    auto* rv = new QVBoxLayout(right);
    rv->setContentsMargins(4, 4, 4, 4);
    rv->setSpacing(4);

    {
        auto* row = new QHBoxLayout;
        auto* l = new QLabel("RECORDINGS"); l->setStyleSheet(kCaptionStyle);
        m_refreshBtn = new QPushButton("Refresh");
        connect(m_refreshBtn, &QPushButton::clicked,
                this, &MainWindow::onRefreshList);
        row->addWidget(l);
        row->addStretch();
        row->addWidget(m_refreshBtn);
        rv->addLayout(row);
    }

    m_recTable = new QTableWidget;
    m_recTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_recTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_recTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_recTable->setAlternatingRowColors(true);
    m_recTable->verticalHeader()->setVisible(false);
    m_recTable->setColumnCount(5);
    m_recTable->setHorizontalHeaderLabels(
        {"Time", "Freq (MHz)", "Mode", "Duration", "Size"});
    m_recTable->horizontalHeader()->setStretchLastSection(true);
    connect(m_recTable, &QTableWidget::itemSelectionChanged,
            this, &MainWindow::onRecordingSelectionChanged);
    rv->addWidget(m_recTable, 1);

    {
        auto* row = new QHBoxLayout;
        m_replayBtn = new QPushButton("Replay");
        m_exportBtn = new QPushButton("Export…");
        m_deleteBtn = new QPushButton("Delete");
        m_replayBtn->setEnabled(false);
        m_exportBtn->setEnabled(false);
        m_deleteBtn->setEnabled(false);
        connect(m_replayBtn, &QPushButton::clicked, this, &MainWindow::onReplayClicked);
        connect(m_exportBtn, &QPushButton::clicked, this, &MainWindow::onExportClicked);
        connect(m_deleteBtn, &QPushButton::clicked, this, &MainWindow::onDeleteClicked);
        row->addStretch();
        row->addWidget(m_replayBtn);
        row->addWidget(m_exportBtn);
        row->addWidget(m_deleteBtn);
        rv->addLayout(row);
    }

    return right;
}

// ── Connection ───────────────────────────────────────────────────────────

void MainWindow::onConnectClicked()
{
    const QString host = m_hostEdit->text().trimmed();
    const quint16 port = static_cast<quint16>(m_portSpin->value());
    m_tci->connectToServer(host, port);
}

void MainWindow::onDisconnectClicked()
{
    if (m_recording) stopRecording();
    m_tci->disconnectFromServer();
}

void MainWindow::onConnectionChanged(bool connected)
{
    m_connectBtn->setEnabled(!connected);
    m_disconnectBtn->setEnabled(connected);
    m_recordBtn->setEnabled(connected);
    m_statusDot->setStyleSheet(connected ? kStatusOnline : kStatusOffline);
    m_statusText->setText(connected ? "Connected" : "Offline");
    m_sbConn->setText(connected
        ? QString("Connected to %1").arg(m_tci->currentUrl().toString())
        : "Disconnected");
}

void MainWindow::onErrorText(const QString& text)
{
    statusBar()->showMessage(QString("Error: %1").arg(text), 5000);
}

// ── TCI events ───────────────────────────────────────────────────────────

void MainWindow::onVfoChanged(int rx, int /*vfo*/, qint64 /*hz*/)
{
    if (rx == 0) refreshLiveLabels();
}

void MainWindow::onModeChanged(int rx, const QString& /*mode*/)
{
    if (rx == 0) refreshLiveLabels();
}

void MainWindow::onIqSampleRateChanged(int /*rate*/)
{
    refreshLiveLabels();
}

void MainWindow::onBinaryFrame(const QByteArray& payload)
{
    ++m_framesCaptured;
    m_bytesCaptured += payload.size();
    m_sbBytes->setText(humanBytes(m_bytesCaptured));
    m_sbFrames->setText(QString("%1 frames").arg(m_framesCaptured));
    m_bytesLabel->setText(humanBytes(m_bytesCaptured));

    const float* samples = nullptr;
    int   iqPairs = 0;
    int   rate    = 0;
    if (!parseIqFrame(payload, samples, iqPairs, rate)) return;

    updateLevelMeter(samples, iqPairs);

    if (m_recording) {
        // Open the WAV lazily on the first IQ frame so we can use the
        // sample rate from the actual data stream rather than guessing.
        if (!m_wavFile.isOpen() && rate > 0) {
            m_wavSampleRate = rate;
            wavOpen(m_currentRecording.path, rate);
        }
        if (m_wavFile.isOpen()) wavAppend(samples, iqPairs);
    }
}

bool MainWindow::parseIqFrame(const QByteArray& payload,
                              const float*& samplesOut,
                              int& iqPairsOut,
                              int& sampleRateOut) const
{
    if (payload.size() < int(sizeof(TciBinaryHeader))) return false;
    TciBinaryHeader hdr;
    std::memcpy(&hdr, payload.constData(), sizeof(hdr));

    // The header fields are written in native byte order by AetherSDR
    // (memcpy of the struct, no swapping). We read them the same way.
    if (hdr.type     != 0)     return false;   // 0 = IQ
    if (hdr.channels != 2)     return false;   // I+Q = stereo
    if (hdr.format   != 3)     return false;   // 3 = float32

    const int payloadBytes  = int(payload.size() - sizeof(hdr));
    const int floats        = payloadBytes / int(sizeof(float));
    const int expectedIqPairs = int(hdr.length) / 2;

    // Trust the actual byte count over the header `length` if they
    // disagree — header could be truncated mid-stream.
    const int iqPairs = std::min(floats / 2, expectedIqPairs);
    if (iqPairs <= 0) return false;

    samplesOut   = reinterpret_cast<const float*>(payload.constData() + sizeof(hdr));
    iqPairsOut   = iqPairs;
    sampleRateOut = int(hdr.sampleRate);
    return true;
}

void MainWindow::updateLevelMeter(const float* samples, int iqPairs)
{
    // Peak |I+jQ| over the frame.  Float32 IQ from a Flex DAX stream
    // is normalised so 1.0 ≈ full scale; clamp accordingly.
    float peak = 0.f;
    for (int i = 0; i < iqPairs; ++i) {
        const float I = samples[i * 2 + 0];
        const float Q = samples[i * 2 + 1];
        const float mag = std::sqrt(I * I + Q * Q);
        if (mag > peak) peak = mag;
    }
    if (peak > m_peakHold) m_peakHold = peak;
}

void MainWindow::onMeterDecayTick()
{
    // 20 Hz refresh: render the peak-hold value, then decay it for the
    // next frame so the bar drops back smoothly when the signal goes.
    const float v = std::clamp(m_peakHold, 0.0f, 1.0f);
    if (v > 0.f) {
        const float db = 20.0f * std::log10(v);
        // Map -60..0 dB to 0..1000 on the progress bar.
        const int barVal = std::clamp(int((db + 60.0f) * (1000.0f / 60.0f)), 0, 1000);
        m_levelMeter->setValue(barVal);
        m_levelDb->setText(QString::asprintf("%+5.1f dBFS", double(db)));
    } else {
        m_levelMeter->setValue(0);
        m_levelDb->setText("—");
    }
    m_peakHold *= 0.85f;          // -1.4 dB per tick (~28 dB/s)
    if (m_peakHold < 1e-6f) m_peakHold = 0.f;
}

// ── WAV writer (float32 stereo, IQ as L/R) ──────────────────────────────

bool MainWindow::wavOpen(const QString& path, int sampleRate)
{
    m_wavFile.setFileName(path);
    if (!m_wavFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;

    // RIFF header for IEEE float (format=3), 2 channels, sampleRate Hz,
    // 32-bit samples.  We back-patch the size fields on close.
    QByteArray hdr;
    QDataStream ds(&hdr, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);

    ds.writeRawData("RIFF", 4);
    ds << quint32(0);                       // size — patched on close
    ds.writeRawData("WAVE", 4);

    ds.writeRawData("fmt ", 4);
    ds << quint32(16);                      // fmt chunk size
    ds << quint16(3);                       // 3 = IEEE float
    ds << quint16(2);                       // channels
    ds << quint32(sampleRate);              // sample rate
    ds << quint32(sampleRate * 2 * 4);      // byte rate
    ds << quint16(2 * 4);                   // block align
    ds << quint16(32);                      // bits per sample

    ds.writeRawData("data", 4);
    m_wavDataChunkPos = hdr.size();
    ds << quint32(0);                       // data size — patched on close

    m_wavFile.write(hdr);
    m_iqSamplesWritten = 0;
    return true;
}

void MainWindow::wavAppend(const float* samples, int iqPairs)
{
    if (!m_wavFile.isOpen() || iqPairs <= 0) return;
    // Float32 IQ pairs are already in the layout WAV expects: L=I, R=Q.
    const qint64 bytes = qint64(iqPairs) * 2 * sizeof(float);
    m_wavFile.write(reinterpret_cast<const char*>(samples), bytes);
    m_iqSamplesWritten += iqPairs;
}

void MainWindow::wavClose()
{
    if (!m_wavFile.isOpen()) return;
    const qint64 dataBytes = m_wavFile.pos() - m_wavDataChunkPos - 4;
    const qint64 riffSize  = m_wavFile.pos() - 8;

    m_wavFile.seek(4);
    quint32 v = quint32(riffSize);
    m_wavFile.write(reinterpret_cast<const char*>(&v), 4);

    m_wavFile.seek(m_wavDataChunkPos);
    v = quint32(dataBytes);
    m_wavFile.write(reinterpret_cast<const char*>(&v), 4);

    m_wavFile.close();
}

void MainWindow::refreshLiveLabels()
{
    m_vfoLabel->setText(hzToMhzString(m_tci->vfoHz()));
    m_modeLabel->setText(m_tci->mode().isEmpty() ? "—" : m_tci->mode());
    const int rate = m_tci->iqSampleRate();
    m_rateLabel->setText(rate > 0
        ? QString("%1 ksps").arg(rate / 1000.0, 0, 'f', 1)
        : "—");
}

// ── Recording state machine ─────────────────────────────────────────────

void MainWindow::onFreeRunToggled(bool on)
{
    m_durationSpin->setEnabled(!on);
    if (on) m_progress->setFormat("free run");
}

void MainWindow::onRecordClicked()
{
    if (m_recording) stopRecording();
    else             startRecording();
}

void MainWindow::startRecording()
{
    // Build the recording metadata up-front so it's available to
    // whichever code path eventually closes the file.
    m_currentRecording = IqRecording{};
    m_currentRecording.capturedAt   = QDateTime::currentDateTime();
    m_currentRecording.centreFreqHz = m_tci->vfoHz();
    m_currentRecording.sampleRateHz = m_tci->iqSampleRate();
    m_currentRecording.mode         = m_tci->mode();
    m_currentRecording.receiver     = m_receiverCombo->currentIndex();
    m_currentRecording.channel      = m_channelCombo->currentIndex();
    m_currentRecording.filename     = m_currentRecording.defaultStem();

    QDir().mkpath(recordingsDir());
    m_currentRecording.path =
        recordingsDir() + "/" + m_currentRecording.filename + ".iq.wav";

    // TODO: open the WAV file and start streaming binary frames into it.
    // For now we just count frames so the UI feedback is real.

    m_bytesCaptured  = 0;
    m_framesCaptured = 0;
    m_recordStartedAt = QDateTime::currentDateTime();

    // Tell the TCI server to start sending IQ for our chosen receiver.
    // AetherSDR's TCI takes a single TRX argument: `iq_start:<trx>;`.
    // The receiver combo's index IS the TRX number.
    sendAndLog(QString("iq_start:%1;").arg(m_receiverCombo->currentIndex()));

    setRecordingState(true);
    m_recordTimer->start();
}

void MainWindow::stopRecording()
{
    m_recordTimer->stop();
    sendAndLog(QString("iq_stop:%1;").arg(m_receiverCombo->currentIndex()));

    wavClose();

    m_currentRecording.durationMs =
        m_recordStartedAt.msecsTo(QDateTime::currentDateTime());
    m_currentRecording.fileSizeBytes = QFileInfo(m_currentRecording.path).size();
    if (m_wavSampleRate > 0)
        m_currentRecording.sampleRateHz = m_wavSampleRate;

    // Write the sidecar JSON next to the WAV (placeholder — real WAV
    // writer comes later).
    QFile f(m_currentRecording.path + ".json");
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QJsonDocument doc(m_currentRecording.toJson());
        f.write(doc.toJson(QJsonDocument::Indented));
    }

    setRecordingState(false);
    scanRecordingsDirectory();
    statusBar()->showMessage(
        QString("Saved metadata sidecar for %1 (%2 frames, %3)")
            .arg(m_currentRecording.filename)
            .arg(m_framesCaptured)
            .arg(humanBytes(m_bytesCaptured)),
        5000);
}

void MainWindow::onRecordTimerTick()
{
    if (!m_recording) return;
    const qint64 elapsedMs = m_recordStartedAt.msecsTo(QDateTime::currentDateTime());

    if (m_freeRunCheck->isChecked()) {
        const int sec = static_cast<int>(elapsedMs / 1000);
        m_progress->setFormat(QString("recording — %1 s").arg(sec));
        m_progress->setValue((sec * 7) % 100);   // visual indeterminate-ish
    } else {
        const qint64 totalMs = qint64(m_durationSpin->value()) * 1000;
        const int pct = totalMs > 0 ? int(100 * elapsedMs / totalMs) : 0;
        m_progress->setValue(qBound(0, pct, 100));
        m_progress->setFormat(QString("recording %1%").arg(qBound(0, pct, 100)));
        if (elapsedMs >= totalMs) {
            stopRecording();
        }
    }
}

void MainWindow::setRecordingState(bool recording)
{
    m_recording = recording;
    if (recording) {
        m_recordBtn->setText("■ STOP");
        m_recordBtn->setStyleSheet(kRecordActiveStyle);
        m_statusDot->setStyleSheet(kStatusRecording);
        m_statusText->setText("Recording");
        m_durationSpin->setEnabled(false);
        m_freeRunCheck->setEnabled(false);
        m_receiverCombo->setEnabled(false);
        m_channelCombo->setEnabled(false);
    } else {
        m_recordBtn->setText("● RECORD");
        m_recordBtn->setStyleSheet(kRecordIdleStyle);
        m_statusDot->setStyleSheet(kStatusOnline);
        m_statusText->setText("Connected");
        m_durationSpin->setEnabled(!m_freeRunCheck->isChecked());
        m_freeRunCheck->setEnabled(true);
        m_receiverCombo->setEnabled(true);
        m_channelCombo->setEnabled(true);
        m_progress->setValue(0);
        m_progress->setFormat("idle");
    }
}

// ── Recordings list ──────────────────────────────────────────────────────

QString MainWindow::recordingsDir() const
{
    const QString docs =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return docs + "/IqCapture/recordings";
}

void MainWindow::scanRecordingsDirectory()
{
    m_recTable->setRowCount(0);
    QDir d(recordingsDir());
    if (!d.exists()) return;

    const QStringList wavs = d.entryList({"*.iq.wav"}, QDir::Files, QDir::Time);
    for (const QString& name : wavs) {
        IqRecording r;
        r.path = d.absoluteFilePath(name);
        r.filename = QFileInfo(name).completeBaseName();

        // Try to load sidecar JSON; fall back to file mtime / size if
        // the sidecar is missing (e.g. external WAVs dropped in here).
        QFile json(r.path + ".json");
        if (json.exists() && json.open(QIODevice::ReadOnly)) {
            const auto doc = QJsonDocument::fromJson(json.readAll());
            if (doc.isObject()) r = IqRecording::fromJson(doc.object());
        } else {
            QFileInfo fi(r.path);
            r.capturedAt    = fi.birthTime().isValid() ? fi.birthTime() : fi.lastModified();
            r.fileSizeBytes = fi.size();
        }

        const int row = m_recTable->rowCount();
        m_recTable->insertRow(row);
        m_recTable->setItem(row, 0, new QTableWidgetItem(
            r.capturedAt.toString("yyyy-MM-dd HH:mm:ss")));
        m_recTable->setItem(row, 1, new QTableWidgetItem(
            r.centreFreqHz > 0 ? QString::number(r.centreFreqHz / 1.0e6, 'f', 6) : "—"));
        m_recTable->setItem(row, 2, new QTableWidgetItem(r.mode.isEmpty() ? "—" : r.mode));
        m_recTable->setItem(row, 3, new QTableWidgetItem(
            r.durationMs > 0 ? QString::number(r.durationMs / 1000.0, 'f', 1) + " s" : "—"));
        m_recTable->setItem(row, 4, new QTableWidgetItem(humanBytes(r.fileSizeBytes)));

        // Stash full path in row 0's UserRole for action handlers.
        m_recTable->item(row, 0)->setData(Qt::UserRole, r.path);
    }
    m_recTable->resizeColumnsToContents();
    m_recTable->horizontalHeader()->setStretchLastSection(true);
}

void MainWindow::onRefreshList()
{
    scanRecordingsDirectory();
}

void MainWindow::onRecordingSelectionChanged()
{
    const bool hasSel = !m_recTable->selectedItems().isEmpty();
    m_replayBtn->setEnabled(hasSel);
    m_exportBtn->setEnabled(hasSel);
    m_deleteBtn->setEnabled(hasSel);
}

void MainWindow::onReplayClicked()
{
    const auto rows = m_recTable->selectionModel()->selectedRows();
    if (rows.isEmpty()) return;
    const QString path = m_recTable->item(rows.first().row(), 0)
                             ->data(Qt::UserRole).toString();
    if (path.isEmpty()) return;

    // Note: replaying interleaved IQ as audio sounds like noise — this
    // is intentional for now (sanity-check that the file plays at all).
    // Proper replay (downconvert to audio / feed to a virtual audio
    // cable) is a later feature.
    m_player->setSource(QUrl::fromLocalFile(path));
    m_player->play();
    statusBar()->showMessage(QString("Replaying %1").arg(QFileInfo(path).fileName()), 3000);
}

void MainWindow::onExportClicked()
{
    const auto rows = m_recTable->selectionModel()->selectedRows();
    if (rows.isEmpty()) return;
    const QString src = m_recTable->item(rows.first().row(), 0)
                            ->data(Qt::UserRole).toString();
    if (src.isEmpty()) return;

    const QString dst = QFileDialog::getSaveFileName(
        this, "Export recording", QFileInfo(src).fileName(),
        "IQ WAV (*.wav);;All files (*)");
    if (dst.isEmpty()) return;

    if (QFile::exists(dst)) QFile::remove(dst);
    if (!QFile::copy(src, dst)) {
        QMessageBox::warning(this, "Export failed",
                             QString("Could not copy to %1").arg(dst));
        return;
    }
    // Also copy the sidecar if present.
    const QString sidecar = src + ".json";
    if (QFile::exists(sidecar)) {
        const QString dstSidecar = dst + ".json";
        if (QFile::exists(dstSidecar)) QFile::remove(dstSidecar);
        QFile::copy(sidecar, dstSidecar);
    }
    statusBar()->showMessage(QString("Exported to %1").arg(dst), 3000);
}

void MainWindow::onDeleteClicked()
{
    const auto rows = m_recTable->selectionModel()->selectedRows();
    if (rows.isEmpty()) return;
    const QString path = m_recTable->item(rows.first().row(), 0)
                             ->data(Qt::UserRole).toString();
    if (path.isEmpty()) return;

    if (QMessageBox::question(this, "Delete recording",
            QString("Delete %1 and its sidecar?").arg(QFileInfo(path).fileName()),
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    QFile::remove(path);
    QFile::remove(path + ".json");
    scanRecordingsDirectory();
}

} // namespace IqCap
