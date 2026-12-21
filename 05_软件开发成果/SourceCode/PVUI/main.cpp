#include "PipeWizardDialog.h"

#include <QApplication>
#include <QStyleFactory>

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling, true);
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("PV-PipeStress-UI"));
    app.setOrganizationName(QStringLiteral("PV-Group-5"));
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    PV::PipeWizardDialog dlg;
    dlg.show();
    return app.exec();
}