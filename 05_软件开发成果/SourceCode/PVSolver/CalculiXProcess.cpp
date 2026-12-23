#include "CalculiXProcess.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace PV {
CalculiXProcess::CalculiXProcess(QObject *parent) : QObject(parent) {
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    m_watchdog.setSingleShot(true);
#ifdef Q_OS_WIN
    m_process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        // Assign the suspended Python process to a job before it can spawn ccx.
        args->flags |= CREATE_SUSPENDED | CREATE_NO_WINDOW;
    });
#endif
    connect(&m_process, &QProcess::started, this, [this] {
#ifdef Q_OS_WIN
        auto pi = m_process.pid(); // Qt 5 Windows PROCESS_INFORMATION pointer.
        if (!pi || !AssignProcessToJobObject(static_cast<HANDLE>(m_job), pi->hProcess)) {
            m_process.kill();
            fail(QStringLiteral("PV-E006"),QStringLiteral("Cannot contain solver process in Windows job"));
            return;
        }
        if (ResumeThread(pi->hThread) == DWORD(-1)) {
            closeJob();
            m_process.kill();
            fail(QStringLiteral("PV-E006"),QStringLiteral("Cannot resume solver process"));
            return;
        }
#endif
        emit started();
    });
    connect(&m_process,&QProcess::readyReadStandardOutput,this,[this] {
        m_output += m_process.readAllStandardOutput();
    });
    connect(&m_process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(QStringLiteral("PV-E004"),m_process.errorString());
    });
    connect(&m_watchdog,&QTimer::timeout,this,[this] {
        cancel();
    });
    connect(&m_process,QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished),this,
            [this](int code,QProcess::ExitStatus status) {
        m_output += m_process.readAllStandardOutput();
        saveLog();
        closeJob();
        m_watchdog.stop();
        if (!m_active) return;
        if (m_cancelled) {
            fail(QStringLiteral("PV-E006"),QStringLiteral("Solver cancelled or watchdog timeout"));
            return;
        }
        if (status != QProcess::NormalExit || code != 0) {
            const QString output = QString::fromUtf8(m_output);
            const auto match = QRegularExpression(QStringLiteral("PV-E00[4-7]")).match(output);
            fail(match.hasMatch() ? match.captured() : QStringLiteral("PV-E006"),output.right(3000));
            return;
        }
        QFile file(m_resultFile);
        if (!file.open(QIODevice::ReadOnly)) {
            fail(QStringLiteral("PV-E007"),QStringLiteral("Missing result JSON"));
            return;
        }
        QJsonParseError parseError;
        const auto doc = QJsonDocument::fromJson(file.readAll(),&parseError);
        const auto result = doc.object();
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()
            || !result.value(QStringLiteral("max_displacement_mm")).isDouble()
            || !result.value(QStringLiteral("max_von_mises_stress_MPa")).isDouble()
            || !QFileInfo::exists(result.value(QStringLiteral("frd_file")).toString())
            || !QFileInfo::exists(result.value(QStringLiteral("nodal_file")).toString())) {
            fail(QStringLiteral("PV-E007"),QStringLiteral("Malformed result JSON or missing result files"));
            return;
        }
        m_active = false;
        m_error.clear();
        emit finished(result);
    });
}

CalculiXProcess::~CalculiXProcess() {
    disconnect(&m_process,nullptr,this,nullptr);
    closeJob();
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(3000);
    }
}

void CalculiXProcess::closeJob() {
#ifdef Q_OS_WIN
    if (m_job) {
        CloseHandle(static_cast<HANDLE>(m_job));
        m_job = nullptr;
    }
#endif
}

void CalculiXProcess::saveLog() {
    if (m_logFile.isEmpty()) return;
    QSaveFile file(m_logFile);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(m_output);
        file.commit();
    }
}

void CalculiXProcess::fail(const QString &code,const QString &message) {
    m_error = code+QStringLiteral(" ")+message;
    m_active = false;
    m_watchdog.stop();
    saveLog();
    closeJob();
    emit failed(code,message);
}

bool CalculiXProcess::start(const SolverOptions &o) {
    if (m_active || m_process.state() != QProcess::NotRunning) {
        m_error = QStringLiteral("PV-E006 Solver is already running");
        return false;
    }
    m_error.clear();
    m_output.clear();
    m_resultFile.clear();
    m_logFile.clear();
    m_cancelled = false;
    if (o.timeoutSeconds < 1 || o.timeoutSeconds > 86400
        || !QRegularExpression(QStringLiteral("^[A-Za-z][A-Za-z0-9_]{0,39}$")).match(o.jobName).hasMatch()
        || !QFileInfo::exists(o.adapterScript) || !QFileInfo::exists(o.configFile)
        || o.workDirectory.isEmpty()) {
        fail(QStringLiteral("PV-E005"),QStringLiteral("Invalid solver options/config/script"));
        return false;
    }
    const QString python = QStandardPaths::findExecutable(o.pythonExecutable);
    const QString ccx = QStandardPaths::findExecutable(o.calculixExecutable);
    if (python.isEmpty() || ccx.isEmpty()) {
        fail(QStringLiteral("PV-E004"),QStringLiteral("Python or CalculiX executable is unavailable"));
        return false;
    }
    if (!QDir().mkpath(o.workDirectory)) {
        fail(QStringLiteral("PV-E005"),QStringLiteral("Cannot create solver work directory"));
        return false;
    }
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_resultFile = QDir(o.workDirectory).absoluteFilePath(QStringLiteral("summary_")+id+QStringLiteral(".json"));
    m_logFile = QDir(o.workDirectory).absoluteFilePath(QStringLiteral("bridge_")+id+QStringLiteral(".log"));
#ifdef Q_OS_WIN
    m_job = CreateJobObjectW(nullptr,nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!m_job || !SetInformationJobObject(static_cast<HANDLE>(m_job),JobObjectExtendedLimitInformation,&limits,sizeof(limits))) {
        fail(QStringLiteral("PV-E006"),QStringLiteral("Cannot create Windows solver job"));
        return false;
    }
#endif
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("PYTHONIOENCODING"),QStringLiteral("utf-8"));
    m_process.setProcessEnvironment(environment);
    m_process.setWorkingDirectory(QFileInfo(o.configFile).absolutePath());
    const QStringList arguments = {QFileInfo(o.adapterScript).absoluteFilePath(),QFileInfo(o.configFile).absoluteFilePath(),
        QStringLiteral("--executable"),ccx,QStringLiteral("--work-directory"),QDir(o.workDirectory).absolutePath(),
        QStringLiteral("--job-name"),o.jobName,QStringLiteral("--timeout"),QString::number(o.timeoutSeconds),
        QStringLiteral("--output"),m_resultFile};
    m_active = true;
    m_watchdog.start((o.timeoutSeconds+15)*1000);
    m_process.start(python,arguments);
    return true;
}

void CalculiXProcess::cancel() {
    if (!m_active) return;
    m_cancelled = true;
    closeJob();
    m_process.kill();
}
}
