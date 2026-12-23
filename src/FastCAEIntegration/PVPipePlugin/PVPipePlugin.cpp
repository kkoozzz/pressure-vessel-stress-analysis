#include "PVPipePlugin.h"

#include "FITK_Kernel/FITKAppFramework/FITKAppFramework.h"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <QLibrary>
#include <QFile>
#include <QDateTime>

namespace
{
    QString findPVUIExe()
    {
        // 1. 环境变量优先
        const QString envPath = qEnvironmentVariable("PV_PRESSURE_UI_EXE");
        if (!envPath.isEmpty() && QFileInfo::exists(envPath))
            return envPath;

        // 2. 与插件或 FastCAE 程序同目录
        const QString exeDir = QCoreApplication::applicationDirPath();
        const QStringList candidates = {
            exeDir + QStringLiteral("/PVUI.exe"),
            exeDir + QStringLiteral("/../../../../成品_可运行版/PVUI.exe")
        };
        for (const QString& p : candidates)
        {
            const QFileInfo fi(p);
            if (fi.exists() && fi.isFile())
                return fi.canonicalFilePath();
        }

        // 3. 上次选择过的路径
        QSettings settings(QStringLiteral("PVPipe"), QStringLiteral("PVPipePlugin"));
        const QString saved = settings.value(QStringLiteral("pvuiExe")).toString();
        if (!saved.isEmpty() && QFileInfo::exists(saved))
            return saved;
        return QString();
    }

    QString pickPVUIExe(QWidget* parent)
    {
        const QString path = QFileDialog::getOpenFileName(
            parent,
            QStringLiteral("选择压力管道工作台程序 PVUI.exe"),
            QCoreApplication::applicationDirPath(),
            QStringLiteral("可执行文件 (*.exe);;所有文件 (*.*)"));
        if (path.isEmpty())
            return QString();

        QSettings settings(QStringLiteral("PVPipe"), QStringLiteral("PVPipePlugin"));
        settings.setValue(QStringLiteral("pvuiExe"), path);
        return path;
    }
}

PVPipePlugin::PVPipePlugin(QLibrary* dylibrary)
    : AppFrame::FITKAbstractPlugin(dylibrary)
{
}

PVPipePlugin::~PVPipePlugin() = default;

QString PVPipePlugin::getPluginName()
{
    return QStringLiteral("PVPipePlugin");
}

bool PVPipePlugin::exec()
{
    openWorkbench();
    return true;
}

void PVPipePlugin::install()
{
    QFile log(QDir::tempPath() + QStringLiteral("/PVPipePlugin.log"));
    if (log.open(QIODevice::Append | QIODevice::Text))
    {
        log.write(QDateTime::currentDateTime().toString(Qt::ISODate).toUtf8());
        log.write(" PVPipePlugin installed\n");
        log.close();
    }

    // 主窗口在插件加载时由 FITKApplication 创建，使用定时器确保已经进入事件循环。
    QTimer::singleShot(1200, qApp, [this]() {
        attachMenu();
    });
}

void PVPipePlugin::unInstall()
{
    if (m_menu)
    {
        m_menu->deleteLater();
        m_menu = nullptr;
        m_action = nullptr;
    }
}

void PVPipePlugin::attachMenu()
{
    if (m_menu)
        return;

    QWidget* mainWindow = nullptr;
    const auto widgets = QApplication::topLevelWidgets();
    for (QWidget* w : widgets)
    {
        if (qobject_cast<QMainWindow*>(w))
        {
            mainWindow = w;
            break;
        }
    }

    if (!mainWindow)
    {
        // 某些启动时序下主窗口尚未注册为顶层窗口，稍后重试一次。
        QTimer::singleShot(1500, qApp, [this]() {
            attachMenu();
        });
        return;
    }

    auto* mw = qobject_cast<QMainWindow*>(mainWindow);
    if (!mw || !mw->menuBar())
        return;

    m_mainWindow = mainWindow;
    m_menu = mw->menuBar()->addMenu(QStringLiteral("压力管道分析"));
    m_action = m_menu->addAction(QStringLiteral("打开压力管道分析工作台"));
    {
        QFile log(QDir::tempPath() + QStringLiteral("/PVPipePlugin.log"));
        if (log.open(QIODevice::Append | QIODevice::Text))
        {
            log.write(QDateTime::currentDateTime().toString(Qt::ISODate).toUtf8());
            log.write(" menu attached\n");
            log.close();
        }
    }
    QObject::connect(m_action, &QAction::triggered, m_action, [this]() {
        openWorkbench();
    });
}

void PVPipePlugin::openWorkbench()
{
    QString exe = findPVUIExe();
    if (exe.isEmpty())
    {
        QMessageBox::information(
            m_mainWindow ? m_mainWindow : nullptr,
            QStringLiteral("压力管道分析"),
            QStringLiteral("尚未找到压力管道分析工作台 PVUI.exe。\n请选择 成品_可运行版\\PVUI.exe 所在位置。"));
        exe = pickPVUIExe(m_mainWindow);
        if (exe.isEmpty())
            return;
    }

    const QString workDir = QFileInfo(exe).absolutePath();
    const bool ok = QProcess::startDetached(exe, QStringList(), workDir);
    if (!ok)
    {
        QMessageBox::warning(
            m_mainWindow ? m_mainWindow : nullptr,
            QStringLiteral("压力管道分析"),
            QStringLiteral("启动压力管道分析工作台失败：\n%1").arg(exe));
    }
}