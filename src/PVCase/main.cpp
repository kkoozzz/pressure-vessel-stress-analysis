#include "PipeWizardDialog.h"

#include <QApplication>
#include <QStyleFactory>
#include <QStringList>
#include <QTimer>

#include <cstdio>

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling, true);
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("PV-PipeStress-UI"));
    app.setOrganizationName(QStringLiteral("PV-Group-5"));
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    PV::PipeWizardDialog dlg;

    // 离屏自测（powershell：$env:QT_QPA_PLATFORM="offscreen"; PVUI.exe --selftest）
    // 按界面默认参数走完 5 号流体 → 3 号网格 → 4 号求解 → 7 号导出，用于回归验证。
    if (argc > 1 && QString::fromLocal8Bit(argv[1]) == QStringLiteral("--selftest")) {
        const QByteArray shot = qgetenv("PV_SELFTEST_SHOT"); // 可选：整个界面截图留证（离屏可用）
        dlg.runSelfTest();
        auto *poll = new QTimer(&app);
        QObject::connect(poll, &QTimer::timeout, [&]() {
            if (dlg.selfTestFinished()) {
                if (!shot.isEmpty()) {
                    dlg.resize(1400, 880);
                    dlg.show();
                    QCoreApplication::processEvents();
                    dlg.grab().save(QString::fromLocal8Bit(shot));
                }
                std::fputs(dlg.selfTestSummary().toUtf8().constData(), stdout);
                std::fputs("\n", stdout);
                std::fflush(stdout);
                app.exit(dlg.selfTestOk() ? 0 : 2);
            }
        });
        poll->start(100);
        QTimer::singleShot(180000, &app, [&]() { app.exit(3); });
        return app.exec();
    }

    dlg.show();
    return app.exec();
}
