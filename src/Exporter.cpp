#include "Exporter.h"

#include <QFile>

#include <algorithm>

Exporter::Exporter(QObject *parent) : QObject(parent) {}

void Exporter::start(const QString &ffmpeg, const ExportPlan &plan, const QString &outPath)
{
    m_ffmpeg = ffmpeg;
    m_out = outPath;
    m_jobs = plan.jobs;
    m_index = -1;
    m_total = 0;
    m_done = 0;
    m_cancelled = false;
    for (const Job &j : m_jobs)
        m_total += j.duration;
    runNext();
}

void Exporter::cancel()
{
    m_cancelled = true;
    if (m_proc)
        m_proc->kill();
}

void Exporter::runNext()
{
    if (m_index >= 0)
        m_done += m_jobs[m_index].duration;
    ++m_index;
    if (m_index >= m_jobs.size()) {
        emit progress(1.0);
        emit finished(true, QStringLiteral("Saved %1").arg(m_out));
        return;
    }
    const Job &j = m_jobs[m_index];
    emit jobStarted(j.label);
    QStringList shown;
    for (const QString &a : j.args)
        shown << (a.contains(' ') ? '"' + a + '"' : a);
    emit logLine(QStringLiteral("> ffmpeg ") + shown.join(' '));

    m_buf.clear();
    m_lastErrors.clear();
    auto *p = new QProcess(this);
    m_proc = p;
    connect(p, &QProcess::readyReadStandardOutput, this, &Exporter::onStdout);
    connect(p, &QProcess::readyReadStandardError, this, [this, p] {
        for (const QByteArray &l : p->readAllStandardError().split('\n')) {
            const QString s = QString::fromUtf8(l).trimmed();
            if (s.isEmpty())
                continue;
            emit logLine(s);
            m_lastErrors << s;
            if (m_lastErrors.size() > 5)
                m_lastErrors.removeFirst();
        }
    });
    connect(p, &QProcess::finished, this, &Exporter::onFinished);
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            p->deleteLater();
            m_proc = nullptr;
            fail(QStringLiteral("Could not start ffmpeg (%1).").arg(m_ffmpeg));
        }
    });
    p->start(m_ffmpeg, j.args);
}

void Exporter::onStdout()
{
    if (!m_proc)
        return;
    m_buf += m_proc->readAllStandardOutput();
    int nl;
    while ((nl = m_buf.indexOf('\n')) >= 0) {
        const QByteArray line = m_buf.left(nl).trimmed();
        m_buf.remove(0, nl + 1);
        if (line.startsWith("out_time_us=") && m_total > 0) {
            bool ok = false;
            const double t = line.mid(12).toDouble(&ok) / 1e6;
            if (ok && t >= 0) {
                const double cur = std::min(t, m_jobs[m_index].duration);
                emit progress(std::min(1.0, (m_done + cur) / m_total));
            }
        }
    }
}

void Exporter::onFinished(int code, QProcess::ExitStatus status)
{
    QProcess *p = m_proc;
    m_proc = nullptr;
    if (p)
        p->deleteLater();
    if (m_cancelled) {
        fail(QStringLiteral("Export cancelled."));
        return;
    }
    if (status != QProcess::NormalExit || code != 0) {
        fail(QStringLiteral("ffmpeg failed (exit code %1): %2").arg(code).arg(m_lastErrors.join(" / ")));
        return;
    }
    runNext();
}

void Exporter::fail(const QString &message)
{
    QFile::remove(m_out); // don't leave a half-written file behind
    emit finished(false, message);
}
