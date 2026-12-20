#pragma once
#include "ExportPlan.h"

#include <QObject>
#include <QProcess>
#include <QPointer>

// Runs the ffmpeg jobs of an ExportPlan one after another and reports progress.
class Exporter : public QObject {
    Q_OBJECT
public:
    explicit Exporter(QObject *parent = nullptr);
    void start(const QString &ffmpeg, const ExportPlan &plan, const QString &outPath);
    void cancel();
    bool isRunning() const { return m_proc != nullptr; }
    bool wasCancelled() const { return m_cancelled; }

signals:
    void progress(double fraction);       // 0..1 over all jobs
    void jobStarted(const QString &label);
    void logLine(const QString &line);
    void finished(bool ok, const QString &message);

private:
    void runNext();
    void onStdout();
    void onFinished(int code, QProcess::ExitStatus status);
    void fail(const QString &message);

    QString m_ffmpeg, m_out;
    QVector<Job> m_jobs;
    int m_index = -1;
    double m_total = 0, m_done = 0;
    bool m_cancelled = false;
    QByteArray m_buf;
    QStringList m_lastErrors;
    QPointer<QProcess> m_proc;
};
