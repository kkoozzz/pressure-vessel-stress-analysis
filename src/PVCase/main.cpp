#include "PipeWizardDialog.h"

#include <QApplication>
#include <QStyleFactory>
#include <QStringList>
#include <QSurfaceFormat>
#include <QTimer>

#include <QVTKOpenGLNativeWidget.h>

#include <cstdio>
#include <cstring>

#ifdef PV_WITH_FASTCAE
#include "FITK_Kernel/FITKAppFramework/FITKAppFramework.h"
#include "FITK_Kernel/FITKAppFramework/FITKAbstractGlobalDataFactory.h"
#include "FITK_Kernel/FITKAppFramework/FITKAbstractMainWinGenerator.h"
#include "FITK_Kernel/FITKAppFramework/FITKComponentFactory.h"
#include "FITK_Kernel/FITKAppFramework/FITKComponentInterface.h"
#include "FITK_Interface/FITKInterfaceGeometry/FITKGeoCommandList.h"
#include "FITK_Component/FITKGeoCompOCC/FITKGeoCompOCCInterface.h"
#include "FITK/PVGeometryFITKComponent.h"

namespace
{
PV::PipeWizardDialog *g_mainDialog = nullptr;

class PVFastCaeGlobalDataFactory : public AppFrame::FITKAbstractGlobalDataFactory
{
public:
    Core::FITKAbstractDataObject *createGeoData() override
    {
        return new Interface::FITKGeoCommandList;
    }
};

class PVFastCaeComponentFactory : public AppFrame::FITKComponentFactory
{
private:
    QList<AppFrame::FITKComponentInterface *> createComponents() override
    {
        QList<AppFrame::FITKComponentInterface *> list;
        // OCC 几何组件注册 FGTImport 等几何命令，PVGeometry 组件注册 3 号动作操作器所属组件。
        list.append(new OCC::FITKGeoCompOCCInterface);
        list.append(new PVFITK::PVGeometryFITKComponent);
        return list;
    }
};

class PVFastCaeMainWindowGenerator : public AppFrame::FITKAbstractMainwindowGenerator
{
public:
    QWidget *genMainWindow() override
    {
        g_mainDialog = new PV::PipeWizardDialog;
        return g_mainDialog;
    }
    void showWelcomePage() override {}
    bool showPreSettingPage() override { return true; }
    bool loadQssStyle() override { return true; }
    bool loadTranslatorQmFiles() override { return true; }
};
} // namespace
#endif

namespace {
void printUsage()
{
    std::fputs(
        "PVUI / PipeStress V2.0 - 压力管道应力分析工作台\n"
        "用法: PVUI.exe [选项]\n"
        "  --selftest            离屏自测：默认单弯管走完 压力->网格->求解->云图->导出\n"
        "  --batch <spec.json>   批量导出：按 JSON 配置执行参数扫描并写出 batch_summary\n"
        "  --help, -h            显示本帮助并退出\n"
        "  --version             显示版本信息并退出\n"
        "  -libinfo              显示版本与运行时信息并退出\n"
        "环境变量（自测）: PV_SELFTEST_Q/T/L/H/EPS/DZ/MEDIUM/TEE/PATH/BENTTEE/INDEP/SWEEP/OPEN/COMBINED\n"
        "                  PV_GMSH_EXE 指定 gmsh.exe；PV_WORK_DIR 指定 ASCII 工作目录\n"
        "                  批量导出格式见 docs 接口规范 §5.6 与 dist/PV_UI_V1.2/README.md\n",
        stdout);
    std::fflush(stdout);
}

bool isHelpArg(const char *arg)
{
    return arg && (std::strcmp(arg, "--help") == 0 || std::strcmp(arg, "-h") == 0
                   || std::strcmp(arg, "-?") == 0 || std::strcmp(arg, "/?") == 0);
}
}  // namespace

int main(int argc, char *argv[])
{
    // FITK 会接管 --help/-libinfo 并忽略它们；在创建 QApplication/FITKApplication 之前直接处理。
    for (int i = 1; i < argc; ++i) {
        if (isHelpArg(argv[i])) {
            printUsage();
            return 0;
        }
        if (std::strcmp(argv[i], "--version") == 0 || std::strcmp(argv[i], "-libinfo") == 0) {
            std::fputs("PVUI (PipeStress) 2.0  PVStress 2.0  runtime: Qt 5.14.2 / OCC / gmsh 4.5.4 / CalculiX 2.22\n", stdout);
            std::fflush(stdout);
            return 0;
        }
    }
    // 6 号 PVPostView 已迁移到 FastCAE 随附 VTK 9.4（QVTKOpenGLNativeWidget），
    // 必须在创建 QApplication/FITKApplication 之前设置默认 OpenGL 表面格式。
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling, true);

#ifdef PV_WITH_FASTCAE
    AppFrame::FITKApplication app(argc, argv);
    app.regGlobalDataFactory(new PVFastCaeGlobalDataFactory);
    app.regComponentsFactory(new PVFastCaeComponentFactory);
    app.regMainWindowGenerator(new PVFastCaeMainWindowGenerator);
#else
    QApplication app(argc, argv);
    PV::PipeWizardDialog dlg;
#endif

    app.setApplicationName(QStringLiteral("PV-PipeStress-UI"));
    app.setOrganizationName(QStringLiteral("PV-Group-5"));
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    const bool selfTest = argc > 1 && QString::fromLocal8Bit(argv[1]) == QStringLiteral("--selftest");
    // B-023 参数扫描批量导出：PVUI.exe --batch scan.json
    QString batchSpec;
    for (int i = 1; i + 1 < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--batch"))
            batchSpec = QString::fromLocal8Bit(argv[i + 1]);
    }
    const bool batchMode = !batchSpec.isEmpty();

#ifdef PV_WITH_FASTCAE
    if (selfTest || batchMode) {
        // 离屏自测（powershell：$env:QT_QPA_PLATFORM="offscreen"; PVUI.exe --selftest）
        // FITKApplication::exec() 先执行 init()，由生成器创建 g_mainDialog 后再进入事件循环。
        QTimer::singleShot(0, &app, [&]() {
            PV::PipeWizardDialog *dlg = g_mainDialog;
            if (!dlg) {
                std::fputs("PVUI selftest: FastCAE main window was not created\n", stdout);
                std::fflush(stdout);
                app.exit(4);
                return;
            }
            const QByteArray shot = qgetenv("PV_SELFTEST_SHOT");
            if (batchMode)
                dlg->runBatch(batchSpec);
            else
                dlg->runSelfTest();
            auto *poll = new QTimer(&app);
            QObject::connect(poll, &QTimer::timeout, [&, dlg, shot]() {
                if (dlg->selfTestFinished()) {
                    if (!shot.isEmpty()) {
                        dlg->showNormal();
                        dlg->resize(1400, 880);
                        QCoreApplication::processEvents();
                        dlg->grab().save(QString::fromLocal8Bit(shot));
                    }
                    const QByteArray summaryBytes = dlg->selfTestSummary().toUtf8();
                    std::fputs(summaryBytes.constData(), stdout);
                    std::fputs("\n", stdout);
                    std::fflush(stdout);
                    app.exit(dlg->selfTestOk() ? 0 : 2);
                }
            });
            poll->start(100);
            QTimer::singleShot(batchMode ? 3600000 : 180000, &app, [&]() { app.exit(3); });
        });
        return app.exec();
    }

    return app.exec();
#else
    if (selfTest || batchMode) {
        const QByteArray shot = qgetenv("PV_SELFTEST_SHOT");
        if (batchMode)
            dlg.runBatch(batchSpec);
        else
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
        QTimer::singleShot(batchMode ? 3600000 : 180000, &app, [&]() { app.exit(3); });
        return app.exec();
    }

    dlg.show();
    return app.exec();
#endif
}