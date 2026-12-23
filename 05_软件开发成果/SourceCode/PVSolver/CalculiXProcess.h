#pragma once
#include <QObject>
#include <QJsonObject>
#include <QProcess>
#include <QTimer>

namespace PV {
struct SolverOptions {
    QString pythonExecutable;
    QString adapterScript;
    QString calculixExecutable;
    QString configFile;
    QString workDirectory;
    QString jobName = QStringLiteral("pipe_pressure");
    int timeoutSeconds = 1800;
};

// QObject facade usable by FastCAE's GUI thread. Uses a separate Python >=3.10
// process, independent of FastCAE's embedded Python 3.7.
class CalculiXProcess : public QObject {
    Q_OBJECT
public:
    explicit CalculiXProcess(QObject *parent = nullptr);
    ~CalculiXProcess() override;
    bool start(const SolverOptions &options);
    bool isRunning() const { return m_active; }
    QString lastError() const { return m_error; }
    QString resultFile() const { return m_resultFile; }
public slots:
    void cancel();
signals:
    void started();
    void finished(const QJsonObject &result);
    void failed(const QString &code, const QString &message);
private:
    void fail(const QString &code, const QString &message);
    void closeJob();
    void saveLog();
    QProcess m_process;
    QTimer m_watchdog;
    bool m_active = false;
    bool m_cancelled = false;
    QByteArray m_output;
    QString m_error;
    QString m_resultFile;
    QString m_logFile;
#ifdef Q_OS_WIN
    void *m_job = nullptr;
#endif
};
}
