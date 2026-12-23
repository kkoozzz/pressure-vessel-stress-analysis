#include "PVProjectIO.h"

#include "PVFluidCaseAdaptor.h"
#include "PVGeometryAdaptor.h"
#include "PVMaterialAdaptor.h"
#include "PVMeshAdaptor.h"
#include "PVPressureAdaptor.h"
#include "PVResultAdaptor.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtGlobal>

#ifdef Q_OS_WIN
#  include <windows.h>
#endif

#include <vector>

namespace PVProj {

namespace {

bool replaceFileAtomically(const QString &tempPath, const QString &targetPath)
{
#ifdef Q_OS_WIN
    const std::wstring src = QDir::toNativeSeparators(tempPath).toStdWString();
    const std::wstring dst = QDir::toNativeSeparators(targetPath).toStdWString();
    return MoveFileExW(src.c_str(), dst.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    return ::rename(QFile::encodeName(tempPath).constData(),
                    QFile::encodeName(targetPath).constData()) == 0;
#endif
}

} // namespace

QStringList PVProjectIO::requiredGroups()
{
    return { QStringLiteral("geometry"), QStringLiteral("mesh"),
             QStringLiteral("material"), QStringLiteral("fluidcase"),
             QStringLiteral("pressure"), QStringLiteral("result") };
}

ProjectIoResult PVProjectIO::save(const ProjectData &data, const QString &h5Path)
{
    ProjectIoResult res;
    if (h5Path.trimmed().isEmpty()) {
        res.error = ProjectError::ReadWriteFailed;
        res.message = QStringLiteral("工程文件路径为空（PV-E011）");
        return res;
    }

    const QFileInfo fi(h5Path);
    const QString dirPath = fi.absoluteDir().absolutePath();
    if (!QDir().mkpath(dirPath)) {
        res.error = ProjectError::ReadWriteFailed;
        res.message = QStringLiteral("无法创建目录 %1（PV-E011）").arg(dirPath);
        return res;
    }

    const QString tempPath = h5Path + QStringLiteral(".tmp");
    QFile::remove(tempPath);

    ProjectData work = data;
    PVGeometryAdaptor geometryAdaptor(&work.geometry);
    PVMeshAdaptor meshAdaptor(&work.mesh);
    PVMaterialAdaptor materialAdaptor(&work.material);
    PVFluidCaseAdaptor fluidAdaptor(&work.fluidCase);
    PVPressureAdaptor pressureAdaptor(&work.pressure);
    PVResultAdaptor resultAdaptor(&work.result);
    PVHDF5AdaptorBase *adaptors[] = { &geometryAdaptor, &meshAdaptor,   &materialAdaptor,
                                      &fluidAdaptor,   &pressureAdaptor, &resultAdaptor };

    bool ok = false;
    try {
        H5::H5File file(tempPath.toUtf8().constData(), H5F_ACC_TRUNC);
        for (PVHDF5AdaptorBase *adaptor : adaptors) {
            const QByteArray groupName = adaptor->groupName().toUtf8();
            H5::Group group = file.createGroup(groupName.constData());
            if (!adaptor->write(group, res)) {
                file.close();
                QFile::remove(tempPath);
                return res;
            }
            group.close();
        }
        file.close();
        ok = true;
    } catch (const H5::Exception &e) {
        res.error = ProjectError::ReadWriteFailed;
        res.message = QStringLiteral("写入工程文件失败：%1（PV-E011）")
                          .arg(QString::fromUtf8(e.getDetailMsg().c_str()));
    } catch (const std::exception &e) {
        res.error = ProjectError::ReadWriteFailed;
        res.message = QStringLiteral("写入工程文件失败：%1（PV-E011）")
                          .arg(QString::fromUtf8(e.what()));
    }

    if (!ok || res.error != ProjectError::Ok) {
        QFile::remove(tempPath);
        if (res.error == ProjectError::Ok) {
            res.error = ProjectError::ReadWriteFailed;
            res.message = QStringLiteral("写入工程文件失败（PV-E011）");
        }
        return res;
    }

    if (!replaceFileAtomically(tempPath, h5Path)) {
        QFile::remove(tempPath);
        res.error = ProjectError::ReadWriteFailed;
        res.message = QStringLiteral("无法原子替换目标文件 %1（PV-E011）").arg(h5Path);
        return res;
    }

    res.error = ProjectError::Ok;
    res.message = QStringLiteral("写入成功");
    return res;
}

ProjectIoResult PVProjectIO::load(const QString &h5Path, ProjectData *data)
{
    ProjectIoResult res;
    if (!data) {
        res.error = ProjectError::ReadWriteFailed;
        res.message = QStringLiteral("输出参数为空（PV-E011）");
        return res;
    }
    *data = ProjectData();

    if (!QFileInfo::exists(h5Path)) {
        res.error = ProjectError::ReadWriteFailed;
        res.message = QStringLiteral("工程文件不存在：%1（PV-E011）").arg(h5Path);
        return res;
    }

    H5::H5File file;
    try {
        PVH5ErrorSilencer silence;
        file.openFile(h5Path.toUtf8().constData(), H5F_ACC_RDONLY);
    } catch (const H5::Exception &e) {
        res.error = ProjectError::ReadWriteFailed;
        res.message = QStringLiteral("无法打开 HDF5 工程文件：%1（PV-E011）")
                          .arg(QString::fromUtf8(e.getDetailMsg().c_str()));
        return res;
    }

    try {
        QStringList missing;
        for (const QString &name : requiredGroups()) {
            const QByteArray path = (QLatin1Char('/') + name).toUtf8();
            if (H5Lexists(file.getId(), path.constData(), H5P_DEFAULT) <= 0)
                missing << (QLatin1Char('/') + name);
        }
        if (!missing.isEmpty()) {
            file.close();
            res.error = ProjectError::Incompatible;
            res.message = QStringLiteral("工程文件结构缺失，缺少组：%1（PV-E012）")
                              .arg(missing.join(QStringLiteral("、")));
            return res;
        }

        PVGeometryAdaptor geometryAdaptor(&data->geometry);
        PVMeshAdaptor meshAdaptor(&data->mesh);
        PVMaterialAdaptor materialAdaptor(&data->material);
        PVFluidCaseAdaptor fluidAdaptor(&data->fluidCase);
        PVPressureAdaptor pressureAdaptor(&data->pressure);
        PVResultAdaptor resultAdaptor(&data->result);
        PVHDF5AdaptorBase *adaptors[] = { &geometryAdaptor, &meshAdaptor,   &materialAdaptor,
                                          &fluidAdaptor,   &pressureAdaptor, &resultAdaptor };

        for (PVHDF5AdaptorBase *adaptor : adaptors) {
            const QByteArray groupName = adaptor->groupName().toUtf8();
            H5::Group group = file.openGroup(groupName.constData());
            if (!adaptor->read(group, res)) {
                file.close();
                return res;
            }
            group.close();
        }
        file.close();
    } catch (const H5::Exception &e) {
        try {
            file.close();
        } catch (...) {
        }
        res.error = ProjectError::ReadWriteFailed;
        res.message = QStringLiteral("读取工程文件失败：%1（PV-E011）")
                          .arg(QString::fromUtf8(e.getDetailMsg().c_str()));
        return res;
    } catch (const std::exception &e) {
        try {
            file.close();
        } catch (...) {
        }
        res.error = ProjectError::ReadWriteFailed;
        res.message = QStringLiteral("读取工程文件失败：%1（PV-E011）")
                          .arg(QString::fromUtf8(e.what()));
        return res;
    }

    res.error = ProjectError::Ok;
    res.message = QStringLiteral("读取成功");
    return res;
}

} // namespace PVProj
