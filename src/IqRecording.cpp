#include "IqRecording.h"

#include <QJsonObject>

namespace IqCap {

QJsonObject IqRecording::toJson() const
{
    QJsonObject o;
    o["filename"]       = filename;
    o["path"]           = path;
    o["capturedAt"]     = capturedAt.toString(Qt::ISODateWithMs);
    o["centreFreqHz"]   = centreFreqHz;
    o["sampleRateHz"]   = sampleRateHz;
    o["mode"]           = mode;
    o["antenna"]        = antenna;
    o["callsign"]       = callsign;
    o["durationMs"]     = durationMs;
    o["fileSizeBytes"]  = fileSizeBytes;
    o["receiver"]       = receiver;
    o["channel"]        = channel;
    return o;
}

IqRecording IqRecording::fromJson(const QJsonObject& o)
{
    IqRecording r;
    r.filename       = o.value("filename").toString();
    r.path           = o.value("path").toString();
    r.capturedAt     = QDateTime::fromString(o.value("capturedAt").toString(), Qt::ISODateWithMs);
    r.centreFreqHz   = o.value("centreFreqHz").toVariant().toLongLong();
    r.sampleRateHz   = o.value("sampleRateHz").toInt();
    r.mode           = o.value("mode").toString();
    r.antenna        = o.value("antenna").toString();
    r.callsign       = o.value("callsign").toString();
    r.durationMs     = o.value("durationMs").toVariant().toLongLong();
    r.fileSizeBytes  = o.value("fileSizeBytes").toVariant().toLongLong();
    r.receiver       = o.value("receiver").toInt();
    r.channel        = o.value("channel").toInt();
    return r;
}

QString IqRecording::defaultStem() const
{
    const QString stamp = capturedAt.toString("yyyyMMdd-HHmmss");
    const qint64 khz = centreFreqHz / 1000;
    return QString("%1-%2kHz").arg(stamp).arg(khz);
}

} // namespace IqCap
