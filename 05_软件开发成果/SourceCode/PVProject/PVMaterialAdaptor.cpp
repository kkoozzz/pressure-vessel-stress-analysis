#include "PVMaterialAdaptor.h"

namespace PVProj {

PVMaterialAdaptor::PVMaterialAdaptor(MaterialData *data)
    : PVHDF5AdaptorBase(QStringLiteral("material"), QStringLiteral("MPa")), m_data(data)
{
}

bool PVMaterialAdaptor::writeData(H5::Group &group, ProjectIoResult &res)
{
    Q_UNUSED(res);
    const MaterialData &d = *m_data;
    const QString subName = d.name.isEmpty() ? QStringLiteral("default") : d.name;
    H5::Group sub = group.createGroup(subName.toUtf8().constData());

    writeStringAttr(sub, "name", d.name, 128);
    writeDoubleAttr(sub, "E_MPa", d.E_MPa);
    writeDoubleAttr(sub, "nu", d.nu);
    writeDoubleAttr(sub, "density_t_mm3", d.density_t_mm3);
    writeDoubleAttr(sub, "allowable_MPa", d.allowable_MPa);
    writeStringAttr(sub, "allowable_source", d.allowableSource, 128);
    return true;
}

bool PVMaterialAdaptor::readData(const H5::Group &group, ProjectIoResult &res)
{
    MaterialData &d = *m_data;
    d = MaterialData();

    H5::Group target = group;
    bool hasSub = false;
    const hsize_t objCount = group.getNumObjs();
    if (objCount > 0) {
        const std::string subName = group.getObjnameByIdx(0);
        H5::Group sub = group.openGroup(subName);
        // 仅接受含 E_MPa 属性的子组，避免把误建的空组当作材料
        if (sub.attrExists("E_MPa")) {
            target = sub;
            hasSub = true;
        }
    }

    bool nameOk = false;
    d.name = readStringAttr(target, "name", &nameOk);
    if (!nameOk && hasSub) {
        // 兼容未写 name 属性的历史文件：以子组名代称
        const std::string subName = group.getObjnameByIdx(0);
        d.name = QString::fromUtf8(subName.c_str());
    }

    if (!readDoubleAttr(target, "E_MPa", &d.E_MPa)) {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/material 缺少 E_MPa 属性（PV-E012）"));
        return false;
    }
    if (!readDoubleAttr(target, "nu", &d.nu)) {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/material 缺少 nu 属性（PV-E012）"));
        return false;
    }
    // 以下属性允许缺省（旧工程兼容）
    readDoubleAttr(target, "density_t_mm3", &d.density_t_mm3);
    readDoubleAttr(target, "allowable_MPa", &d.allowable_MPa);
    d.allowableSource = readStringAttr(target, "allowable_source");
    return true;
}

} // namespace PVProj
