#pragma once

#include "PVProjectTypes.h"

#include <QString>
#include <QVector>

#include <H5Cpp.h>

#include <vector>

// PVHDF5AdaptorBase —— HDF5 适配器基类
// 设计参考 FastCAE FITK_Interface/FITKInterfaceIOHDF5 的 FITKAbstractHDF5Adaptor：
// 每个数据组一个 Adaptor，基类负责公共属性（unit/version）与属性/数据集读写辅助，
// 子类只实现 writeData()/readData()，由 PVProjectIO 统一调度整个工程文件。
namespace PVProj {

// 屏蔽 HDF5 默认错误栈输出（可选属性缺失、版本不兼容等属正常分支，由调用方处理），析构自动恢复
class PVH5ErrorSilencer
{
public:
    PVH5ErrorSilencer();
    ~PVH5ErrorSilencer();
    PVH5ErrorSilencer(const PVH5ErrorSilencer &) = delete;
    PVH5ErrorSilencer &operator=(const PVH5ErrorSilencer &) = delete;

private:
    H5E_auto2_t m_oldFunc = nullptr;
    void *m_oldClient = nullptr;
};

class PVHDF5AdaptorBase
{
public:
    PVHDF5AdaptorBase(const QString &groupName, const QString &unit);
    virtual ~PVHDF5AdaptorBase() = default;

    QString groupName() const { return m_groupName; }
    QString groupPath() const { return QLatin1Char('/') + m_groupName; }

    // 写组：先写 unit/version，再写组内数据；失败时 res 带 PV-E011
    bool write(H5::Group &group, ProjectIoResult &res);

    // 读组：校验 version（不兼容/缺失 → PV-E012），再读组内数据；失败时 res 带 PV-E011/E012
    bool read(H5::Group &group, ProjectIoResult &res);

protected:
    virtual bool writeData(H5::Group &group, ProjectIoResult &res) = 0;
    virtual bool readData(const H5::Group &group, ProjectIoResult &res) = 0;

    // ---- 属性辅助（FastCAE 同类写法：字符串/数值/布尔属性） ----
    static void writeStringAttr(H5::H5Object &obj, const char *name, const QString &value,
                                size_t len = 512);
    static QString readStringAttr(const H5::H5Object &obj, const char *name, bool *ok = nullptr);
    static void writeDoubleAttr(H5::H5Object &obj, const char *name, double value);
    static bool readDoubleAttr(const H5::H5Object &obj, const char *name, double *value);
    static void writeIntAttr(H5::H5Object &obj, const char *name, int value);
    static bool readIntAttr(const H5::H5Object &obj, const char *name, int *value);
    static void writeBoolAttr(H5::H5Object &obj, const char *name, bool value);
    static bool readBoolAttr(const H5::H5Object &obj, const char *name, bool *value);

    // ---- 数据集辅助（1D/2D double、1D/2D int32） ----
    static void writeDoubleDataset1D(H5::Group &group, const char *name, const QVector<double> &v);
    static bool readDoubleDataset1D(const H5::Group &group, const char *name, QVector<double> *v);
    static void writeDoubleDataset2D(H5::Group &group, const char *name, const QVector<double> &v,
                                     int rows, int cols);
    static bool readDoubleDataset2D(const H5::Group &group, const char *name, QVector<double> *v,
                                    int *rows, int *cols);
    static void writeIntDataset1D(H5::Group &group, const char *name, const QVector<int> &v);
    static bool readIntDataset1D(const H5::Group &group, const char *name, QVector<int> *v);
    static void writeIntDataset2D(H5::Group &group, const char *name, const QVector<int> &v,
                                  int rows, int cols);
    static bool readIntDataset2D(const H5::Group &group, const char *name, QVector<int> *v,
                                 int *rows, int *cols);

    static void writeCommonAttrs(H5::Group &group, const QString &unit);
    static void setError(ProjectIoResult &res, ProjectError error, const QString &message);
    static void addWarning(ProjectIoResult &res, const QString &message);

    QString m_groupName;
    QString m_unit;
    static const QString kVersion; // "1.0"
    static const QString kSupportedMajor; // "1"
};

} // namespace PVProj
