#include "PVHDF5AdaptorBase.h"

#include <QByteArray>

#include <cstring>

namespace PVProj {

const QString PVHDF5AdaptorBase::kVersion = QStringLiteral("1.0");
const QString PVHDF5AdaptorBase::kSupportedMajor = QStringLiteral("1");

PVH5ErrorSilencer::PVH5ErrorSilencer()
{
    H5Eget_auto2(H5E_DEFAULT, &m_oldFunc, &m_oldClient);
    H5Eset_auto2(H5E_DEFAULT, nullptr, nullptr);
}

PVH5ErrorSilencer::~PVH5ErrorSilencer()
{
    H5Eset_auto2(H5E_DEFAULT, m_oldFunc, m_oldClient);
}

PVHDF5AdaptorBase::PVHDF5AdaptorBase(const QString &groupName, const QString &unit)
    : m_groupName(groupName), m_unit(unit)
{
}

void PVHDF5AdaptorBase::setError(ProjectIoResult &res, ProjectError error, const QString &message)
{
    res.error = error;
    res.message = message;
}

void PVHDF5AdaptorBase::addWarning(ProjectIoResult &res, const QString &message)
{
    res.warnings.append(message);
}

void PVHDF5AdaptorBase::writeCommonAttrs(H5::Group &group, const QString &unit)
{
    writeStringAttr(group, "unit", unit, 64);
    writeStringAttr(group, "version", kVersion, 32);
}

bool PVHDF5AdaptorBase::write(H5::Group &group, ProjectIoResult &res)
{
    try {
        writeCommonAttrs(group, m_unit);
        return writeData(group, res);
    } catch (const H5::Exception &e) {
        setError(res, ProjectError::ReadWriteFailed,
                 QStringLiteral("写入组 /%1 失败：%2")
                     .arg(m_groupName, QString::fromUtf8(e.getDetailMsg().c_str())));
        return false;
    } catch (const std::exception &e) {
        setError(res, ProjectError::ReadWriteFailed,
                 QStringLiteral("写入组 /%1 失败：%2")
                     .arg(m_groupName, QString::fromUtf8(e.what())));
        return false;
    }
}

bool PVHDF5AdaptorBase::read(H5::Group &group, ProjectIoResult &res)
{
    PVH5ErrorSilencer silence;
    try {
        bool ok = false;
        const QString version = readStringAttr(group, "version", &ok).trimmed();
        if (!ok || version.isEmpty()) {
            setError(res, ProjectError::Incompatible,
                     QStringLiteral("组 /%1 缺少 version 属性（PV-E012）").arg(m_groupName));
            return false;
        }
        const QString major = version.section(QLatin1Char('.'), 0, 0);
        if (major != kSupportedMajor) {
            setError(res, ProjectError::Incompatible,
                     QStringLiteral("版本不兼容：/%1 version=%2，本模块支持 %3.x（PV-E012）")
                         .arg(m_groupName, version, kSupportedMajor));
            return false;
        }

        bool unitOk = false;
        const QString unit = readStringAttr(group, "unit", &unitOk);
        if (unitOk && !unit.isEmpty() && unit != m_unit) {
            addWarning(res, QStringLiteral("/%1 unit=%2 与预期 %3 不一致，按文件值读取")
                                .arg(m_groupName, unit, m_unit));
        }
        return readData(group, res);
    } catch (const H5::Exception &e) {
        setError(res, ProjectError::ReadWriteFailed,
                 QStringLiteral("读取组 /%1 失败：%2")
                     .arg(m_groupName, QString::fromUtf8(e.getDetailMsg().c_str())));
        return false;
    } catch (const std::exception &e) {
        setError(res, ProjectError::ReadWriteFailed,
                 QStringLiteral("读取组 /%1 失败：%2")
                     .arg(m_groupName, QString::fromUtf8(e.what())));
        return false;
    }
}

// ---------------- 属性辅助 ----------------

void PVHDF5AdaptorBase::writeStringAttr(H5::H5Object &obj, const char *name, const QString &value,
                                        size_t len)
{
    H5::StrType strType(H5::PredType::C_S1, len);
    strType.setCset(H5T_CSET_UTF8);
    strType.setStrpad(H5T_STR_NULLTERM);
    H5::DataSpace space(H5S_SCALAR);
    H5::Attribute attr = obj.createAttribute(name, strType, space);

    const QByteArray bytes = value.toUtf8();
    std::vector<char> buf(len, '\0');
    const int count = qMin(bytes.size(), static_cast<int>(len) - 1);
    if (count > 0)
        std::memcpy(buf.data(), bytes.constData(), static_cast<size_t>(count));
    attr.write(strType, buf.data());
}

QString PVHDF5AdaptorBase::readStringAttr(const H5::H5Object &obj, const char *name, bool *ok)
{
    if (ok)
        *ok = false;
    try {
        H5::Attribute attr = obj.openAttribute(name);
        const H5::StrType type = attr.getStrType();
        const size_t len = static_cast<size_t>(type.getSize());
        std::vector<char> buf(len + 1, '\0');
        attr.read(type, buf.data());
        if (ok)
            *ok = true;
        return QString::fromUtf8(buf.data());
    } catch (const H5::Exception &) {
        return QString();
    }
}

void PVHDF5AdaptorBase::writeDoubleAttr(H5::H5Object &obj, const char *name, double value)
{
    H5::DataSpace space(H5S_SCALAR);
    H5::Attribute attr = obj.createAttribute(name, H5::PredType::NATIVE_DOUBLE, space);
    attr.write(H5::PredType::NATIVE_DOUBLE, &value);
}

bool PVHDF5AdaptorBase::readDoubleAttr(const H5::H5Object &obj, const char *name, double *value)
{
    try {
        H5::Attribute attr = obj.openAttribute(name);
        attr.read(H5::PredType::NATIVE_DOUBLE, value);
        return true;
    } catch (const H5::Exception &) {
        return false;
    }
}

void PVHDF5AdaptorBase::writeIntAttr(H5::H5Object &obj, const char *name, int value)
{
    H5::DataSpace space(H5S_SCALAR);
    H5::Attribute attr = obj.createAttribute(name, H5::PredType::NATIVE_INT, space);
    attr.write(H5::PredType::NATIVE_INT, &value);
}

bool PVHDF5AdaptorBase::readIntAttr(const H5::H5Object &obj, const char *name, int *value)
{
    try {
        H5::Attribute attr = obj.openAttribute(name);
        attr.read(H5::PredType::NATIVE_INT, value);
        return true;
    } catch (const H5::Exception &) {
        return false;
    }
}

void PVHDF5AdaptorBase::writeBoolAttr(H5::H5Object &obj, const char *name, bool value)
{
    writeIntAttr(obj, name, value ? 1 : 0);
}

bool PVHDF5AdaptorBase::readBoolAttr(const H5::H5Object &obj, const char *name, bool *value)
{
    int v = 0;
    if (!readIntAttr(obj, name, &v))
        return false;
    *value = (v != 0);
    return true;
}

// ---------------- 数据集辅助 ----------------

void PVHDF5AdaptorBase::writeDoubleDataset1D(H5::Group &group, const char *name,
                                             const QVector<double> &v)
{
    hsize_t dims[1] = { static_cast<hsize_t>(v.size()) };
    H5::DataSpace space(1, dims);
    H5::DataSet ds = group.createDataSet(name, H5::PredType::NATIVE_DOUBLE, space);
    if (!v.isEmpty())
        ds.write(v.constData(), H5::PredType::NATIVE_DOUBLE);
}

bool PVHDF5AdaptorBase::readDoubleDataset1D(const H5::Group &group, const char *name,
                                            QVector<double> *v)
{
    if (!group.nameExists(name))
        return false;
    H5::DataSet ds = group.openDataSet(name);
    H5::DataSpace space = ds.getSpace();
    if (space.getSimpleExtentNdims() != 1)
        return false;
    hsize_t dims[1] = { 0 };
    space.getSimpleExtentDims(dims);
    v->resize(static_cast<int>(dims[0]));
    if (dims[0] > 0)
        ds.read(v->data(), H5::PredType::NATIVE_DOUBLE);
    return true;
}

void PVHDF5AdaptorBase::writeDoubleDataset2D(H5::Group &group, const char *name,
                                             const QVector<double> &v, int rows, int cols)
{
    hsize_t dims[2] = { static_cast<hsize_t>(rows), static_cast<hsize_t>(cols) };
    H5::DataSpace space(2, dims);
    H5::DataSet ds = group.createDataSet(name, H5::PredType::NATIVE_DOUBLE, space);
    if (rows > 0 && cols > 0)
        ds.write(v.constData(), H5::PredType::NATIVE_DOUBLE);
}

bool PVHDF5AdaptorBase::readDoubleDataset2D(const H5::Group &group, const char *name,
                                            QVector<double> *v, int *rows, int *cols)
{
    if (!group.nameExists(name))
        return false;
    H5::DataSet ds = group.openDataSet(name);
    H5::DataSpace space = ds.getSpace();
    if (space.getSimpleExtentNdims() != 2)
        return false;
    hsize_t dims[2] = { 0, 0 };
    space.getSimpleExtentDims(dims);
    *rows = static_cast<int>(dims[0]);
    *cols = static_cast<int>(dims[1]);
    v->resize(*rows * *cols);
    if (*rows > 0 && *cols > 0)
        ds.read(v->data(), H5::PredType::NATIVE_DOUBLE);
    return true;
}

void PVHDF5AdaptorBase::writeIntDataset1D(H5::Group &group, const char *name,
                                          const QVector<int> &v)
{
    hsize_t dims[1] = { static_cast<hsize_t>(v.size()) };
    H5::DataSpace space(1, dims);
    H5::DataSet ds = group.createDataSet(name, H5::PredType::NATIVE_INT, space);
    if (!v.isEmpty())
        ds.write(v.constData(), H5::PredType::NATIVE_INT);
}

bool PVHDF5AdaptorBase::readIntDataset1D(const H5::Group &group, const char *name, QVector<int> *v)
{
    if (!group.nameExists(name))
        return false;
    H5::DataSet ds = group.openDataSet(name);
    H5::DataSpace space = ds.getSpace();
    if (space.getSimpleExtentNdims() != 1)
        return false;
    hsize_t dims[1] = { 0 };
    space.getSimpleExtentDims(dims);
    v->resize(static_cast<int>(dims[0]));
    if (dims[0] > 0)
        ds.read(v->data(), H5::PredType::NATIVE_INT);
    return true;
}

void PVHDF5AdaptorBase::writeIntDataset2D(H5::Group &group, const char *name, const QVector<int> &v,
                                          int rows, int cols)
{
    hsize_t dims[2] = { static_cast<hsize_t>(rows), static_cast<hsize_t>(cols) };
    H5::DataSpace space(2, dims);
    H5::DataSet ds = group.createDataSet(name, H5::PredType::NATIVE_INT, space);
    if (rows > 0 && cols > 0)
        ds.write(v.constData(), H5::PredType::NATIVE_INT);
}

bool PVHDF5AdaptorBase::readIntDataset2D(const H5::Group &group, const char *name, QVector<int> *v,
                                         int *rows, int *cols)
{
    if (!group.nameExists(name))
        return false;
    H5::DataSet ds = group.openDataSet(name);
    H5::DataSpace space = ds.getSpace();
    if (space.getSimpleExtentNdims() != 2)
        return false;
    hsize_t dims[2] = { 0, 0 };
    space.getSimpleExtentDims(dims);
    *rows = static_cast<int>(dims[0]);
    *cols = static_cast<int>(dims[1]);
    v->resize(*rows * *cols);
    if (*rows > 0 && *cols > 0)
        ds.read(v->data(), H5::PredType::NATIVE_INT);
    return true;
}

} // namespace PVProj
