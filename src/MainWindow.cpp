#include "MainWindow.h"

#include "TciClient.h"

#include <QApplication>
#include <QAudioOutput>
#include <QCheckBox>
#include <QComboBox>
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
      m_player(new QMediaPlayer(this)),
      m_audioOut(new QAudioOutput(this))
{
    setWindowTitle("IQ Capture");
    resize(1100, 680);

    m_player->setAudioOutput(m_audioOut);
    m_recordTimer->setInterval(100);                 // 10 Hz progress / timeout
    connect(m_recordTimer, &QTimer::timeout,
            this, &MainWindow::onRecordTimerTick);

    buildUI();

    connect(m_tci, &TciClient::connectionChanged,    this, &MainWindow::onConnectionChanged);
    connect(m_tci, &TciClient::errorTextReceived,    this, &MainWindow::onErrorText);
    connect(m_tci, &TciClient::vfoChanged,           this, &MainWindow::onVfoChanged);
    connect(m_tci, &TciClient::modeChanged,          this, &MainWindow::onModeChanged);
    connect(m_tci, &TciClient::iqSampleRateChanged,  this, &MainWindow::onIqSampleRateChanged);
    connect(m_tci, &TciClient::binaryFrameReceived,  this, &MainWindow::onBinaryFrame);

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

    // ── Status bar counters ───────────────────────────────────────────
    m_sbConn   = new QLabel("Disconnected");
    m_sbBytes  = new QLabel("0 B");
    m_sbFrames = new QLabel("0 frames");
    statusBar()->addPermanentWidget(m_sbConn);
    statusBar()->addPermanentWidget(m_sbBytes);
    statusBar()->addPermanentWidget(m_sbFrames);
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
    // Per-frame work: count it, count bytes, and (TODO) feed to the WAV
    // writer when we're recording.  The actual binary IQ frame format
    // varies between TCI implementations; we'll wire up the parser once
    // we capture a sample frame from AetherSDR and inspect it.
    ++m_framesCaptured;
    m_bytesCaptured += payload.size();
    m_sbBytes->setText(humanBytes(m_bytesCaptured));
    m_sbFrames->setText(QString("%1 frames").arg(m_framesCaptured));
    m_bytesLabel->setText(humanBytes(m_bytesCaptured));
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

    // Tell the TCI server to start sending IQ for our chosen channel.
    // Exact command varies — `iq_start:<rx>,<chan>;` is the common form.
    m_tci->send(QString("iq_start:%1,%2;")
                    .arg(m_receiverCombo->currentText())
                    .arg(m_channelCombo->currentText()));

    setRecordingState(true);
    m_recordTimer->start();
}

void MainWindow::stopRecording()
{
    m_recordTimer->stop();
    m_tci->send(QString("iq_stop:%1,%2;")
                    .arg(m_receiverCombo->currentText())
                    .arg(m_channelCombo->currentText()));

    m_currentRecording.durationMs =
        m_recordStartedAt.msecsTo(QDateTime::currentDateTime());
    m_currentRecording.fileSizeBytes = m_bytesCaptured;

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
