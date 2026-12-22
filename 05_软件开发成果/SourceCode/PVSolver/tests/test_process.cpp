#include "CalculiXProcess.h"
#include <QtTest>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

class ProcessTests : public QObject {
    Q_OBJECT
private slots:
    void invalidOptions() {
        PV::CalculiXProcess solver;
        QSignalSpy error(&solver,&PV::CalculiXProcess::failed);
        QVERIFY(!solver.start({}));
        QCOMPARE(error.count(),1);
        QCOMPARE(error[0][0].toString(),QStringLiteral("PV-E005"));
    }
    void realSolver() {
        if (qEnvironmentVariableIsEmpty("CCX_EXECUTABLE") || qEnvironmentVariableIsEmpty("PV_ADAPTER_SCRIPT")
            || qEnvironmentVariableIsEmpty("PV_BENCHMARK_CONFIG") || qEnvironmentVariableIsEmpty("PV_PYTHON_EXECUTABLE"))
            QSKIP("Set solver, Python, adapter and benchmark environment variables");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        PV::SolverOptions o;
        o.pythonExecutable=qEnvironmentVariable("PV_PYTHON_EXECUTABLE");
        o.calculixExecutable=qEnvironmentVariable("CCX_EXECUTABLE");
        o.adapterScript=qEnvironmentVariable("PV_ADAPTER_SCRIPT");
        o.configFile=qEnvironmentVariable("PV_BENCHMARK_CONFIG");
        o.workDirectory=temporary.path()+QString::fromUtf8("/求解 结果");
        PV::CalculiXProcess solver;
        QSignalSpy done(&solver,&PV::CalculiXProcess::finished);
        QSignalSpy error(&solver,&PV::CalculiXProcess::failed);
        QVERIFY2(solver.start(o),qPrintable(solver.lastError()));
        QVERIFY(!solver.start(o)); // Busy invocation leaves the running job intact.
        QTRY_VERIFY_WITH_TIMEOUT(done.count()+error.count()>0,30000);
        QVERIFY2(error.isEmpty(),qPrintable(solver.lastError()));
        const auto result=qvariant_cast<QJsonObject>(done[0][0]);
        QVERIFY(result.value("reference_check").toObject().value("passed").toBool());
        QVERIFY(QFile::exists(result.value("nodal_file").toString()));
        QVERIFY(!solver.isRunning());
    }
    void missingExecutable() {
        QTemporaryDir temporary;
        PV::SolverOptions o;
        o.pythonExecutable="no_python_pv_987.exe";
        o.calculixExecutable=o.pythonExecutable;
        o.adapterScript=QCoreApplication::applicationFilePath();
        o.configFile=o.adapterScript;
        o.workDirectory=temporary.path();
        PV::CalculiXProcess solver;
        QSignalSpy error(&solver,&PV::CalculiXProcess::failed);
        QVERIFY(!solver.start(o));
        QCOMPARE(error[0][0].toString(),QStringLiteral("PV-E004"));
    }
    void malformedJson() {
        if (qEnvironmentVariableIsEmpty("PV_PYTHON_EXECUTABLE")) QSKIP("Python path needed");
        QTemporaryDir temporary;
        QFile script(temporary.path()+"/fake.py");
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("import sys,pathlib\np=pathlib.Path(sys.argv[sys.argv.index('--output')+1])\np.write_text('{broken')\n");
        script.close();
        PV::SolverOptions o;
        o.pythonExecutable=qEnvironmentVariable("PV_PYTHON_EXECUTABLE");
        o.calculixExecutable=o.pythonExecutable;
        o.adapterScript=script.fileName();
        o.configFile=script.fileName();
        o.workDirectory=temporary.path();
        PV::CalculiXProcess solver;
        QSignalSpy error(&solver,&PV::CalculiXProcess::failed);
        QVERIFY(solver.start(o));
        QTRY_VERIFY_WITH_TIMEOUT(error.count()==1,10000);
        QCOMPARE(error[0][0].toString(),QStringLiteral("PV-E007"));
    }
    void cancellation() {
        if (qEnvironmentVariableIsEmpty("PV_PYTHON_EXECUTABLE")) QSKIP("Python path needed");
        QTemporaryDir temporary;
        const auto script=temporary.path()+"/sleep.py";
        QFile file(script);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("import subprocess,sys,pathlib,time\n"
                   "p=subprocess.Popen([sys.executable,'-c','import time;time.sleep(60)'])\n"
                   "pathlib.Path(__file__).with_suffix('.pid').write_text(str(p.pid))\n"
                   "time.sleep(60)\n");
        file.close();
        PV::SolverOptions o;
        o.pythonExecutable=qEnvironmentVariable("PV_PYTHON_EXECUTABLE");
        o.calculixExecutable=o.pythonExecutable;
        o.adapterScript=script;
        o.configFile=script;
        o.workDirectory=temporary.path();
        PV::CalculiXProcess solver;
        QSignalSpy started(&solver,&PV::CalculiXProcess::started);
        QSignalSpy error(&solver,&PV::CalculiXProcess::failed);
        QVERIFY(solver.start(o));
        QTRY_VERIFY_WITH_TIMEOUT(started.count()==1,5000);
        const QString pidFile=temporary.path()+"/sleep.pid";
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(pidFile).size()>0,5000);
        QFile pidInput(pidFile);
        QVERIFY(pidInput.open(QIODevice::ReadOnly));
        const auto childPid=pidInput.readAll().trimmed().toULong();
#ifdef Q_OS_WIN
        HANDLE child=OpenProcess(SYNCHRONIZE,FALSE,childPid);
        QVERIFY(child!=nullptr);
#endif
        solver.cancel();
        QTRY_VERIFY_WITH_TIMEOUT(error.count()==1,5000);
#ifdef Q_OS_WIN
        const auto wait=WaitForSingleObject(child,5000);
        CloseHandle(child);
        QCOMPARE(wait,DWORD(WAIT_OBJECT_0));
#endif
        QCOMPARE(error[0][0].toString(),QStringLiteral("PV-E006"));
        QVERIFY(!solver.isRunning());
    }
};
QTEST_GUILESS_MAIN(ProcessTests)
#include "test_process.moc"
