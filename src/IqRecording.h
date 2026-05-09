#pragma once

// IqRecording — metadata for a single captured IQ file.
//
// One recording = one stereo-IQ .wav file (L=I, R=Q) plus a sidecar .json
// file with everything that doesn't fit in the WAV header.  The struct
// here is the in-memory representation; on-disk it round-trips via
// toJson() / fromJson() and the WAV header itself.

#include <QString>
#include <QDateTime>

class QJsonObject;

namespace IqCap {

struct IqRecording {
    QString    filename;        // basename without extension, e.g. "20260509-180415-7150kHz"
    QString    path;            // full path to the .wav (sidecar is path + ".json")
    QDateTime  capturedAt;      // local time the recording started
    qint64     centreFreqHz{0}; // VFO frequency at start of capture
    int        sampleRateHz{0};
    QString    mode;            // "USB", "CW", "DIGU", etc.
    QString    antenna;         // optional, from TCI if available
    QString    callsign;        // operator callsign at capture time
    qint64     durationMs{0};   // populated when recording finishes
    qint64     fileSizeBytes{0};
    int        receiver{0};
    int        channel{0};

    // Convert to a QJsonObject suitable for writing to the sidecar file.
    QJsonObject toJson() const;

    // Hydrate from a QJsonObject read from the sidecar.
    static IqRecording fromJson(const QJsonObject& o);

    // Suggested filename stem from capturedAt + centreFreqHz.
    QString defaultStem() const;
};

} // namespace IqCap
