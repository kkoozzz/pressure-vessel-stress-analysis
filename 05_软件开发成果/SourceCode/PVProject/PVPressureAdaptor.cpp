#include "PVPressureAdaptor.h"

namespace PVProj {

const char *const PVPressureAdaptor::kColumns[11] = {
    "seg", "x_m", "z_m", "v_mps", "Re", "lambda",
    "dpf_Pa", "dpm_Pa", "p_abs_MPa", "p_g_MPa", "dp_MPa"
};

PVPressureAdaptor::PVPressureAdaptor(PressureData *data)
    : PVHDF5AdaptorBase(QStringLiteral("pressure"), QStringLiteral("MPa")), m_data(data)
{
}

bool PVPressureAdaptor::writeData(H5::Group &group, ProjectIoResult &res)
{
    Q_UNUSED(res);
    const PressureData &d = *m_data;
    writeDoubleAttr(group, "p_ext_MPa", d.p_ext_MPa);
    writeBoolAttr(group, "cavitation", d.cavitation);
    writeBoolAttr(group, "external_pressure", d.externalPressure);

    const int n = d.rows.size();
    if (n > 0) {
        QVector<int> seg;
        QVector<double> cols[10];
        seg.reserve(n);
        for (int c = 0; c < 10; ++c)
            cols[c].reserve(n);
        for (const PressureRow &r : d.rows) {
            seg << r.seg;
            cols[0] << r.x_m;
            cols[1] << r.z_m;
            cols[2] << r.v_mps;
            cols[3] << r.Re;
            cols[4] << r.lambda;
            cols[5] << r.dpf_Pa;
            cols[6] << r.dpm_Pa;
            cols[7] << r.p_abs_MPa;
            cols[8] << r.p_g_MPa;
            cols[9] << r.dp_MPa;
        }
        writeIntDataset1D(group, kColumns[0], seg);
        for (int c = 0; c < 10; ++c)
            writeDoubleDataset1D(group, kColumns[c + 1], cols[c]);

        if (d.rowCavitation.size() == n)
            writeIntDataset1D(group, "segment_cavitation", d.rowCavitation);
        if (d.rowExternalPressure.size() == n)
            writeIntDataset1D(group, "segment_external_pressure", d.rowExternalPressure);
    }
    return true;
}

bool PVPressureAdaptor::readData(const H5::Group &group, ProjectIoResult &res)
{
    PressureData &d = *m_data;
    d = PressureData();

    d.p_ext_MPa = 0.101325;
    readDoubleAttr(group, "p_ext_MPa", &d.p_ext_MPa);
    readBoolAttr(group, "cavitation", &d.cavitation);
    readBoolAttr(group, "external_pressure", &d.externalPressure);

    QVector<int> seg;
    if (!readIntDataset1D(group, kColumns[0], &seg)) {
        // 允许无数据（仅建组、未算压力），但组属性须存在
        if (group.attrExists("p_ext_MPa"))
            return true;
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/pressure 既无 seg 数据集也无 p_ext_MPa 属性（PV-E012）"));
        return false;
    }

    const int n = seg.size();
    QVector<double> cols[10];
    for (int c = 0; c < 10; ++c) {
        if (!readDoubleDataset1D(group, kColumns[c + 1], &cols[c]) || cols[c].size() != n) {
            setError(res, ProjectError::Incompatible,
                     QStringLiteral("/pressure 缺少列数据集 %1 或长度与 seg 不一致（PV-E012）")
                         .arg(QLatin1String(kColumns[c + 1])));
            return false;
        }
    }
    d.rows.reserve(n);
    for (int i = 0; i < n; ++i) {
        PressureRow r;
        r.seg = seg.at(i);
        r.x_m = cols[0].at(i);
        r.z_m = cols[1].at(i);
        r.v_mps = cols[2].at(i);
        r.Re = cols[3].at(i);
        r.lambda = cols[4].at(i);
        r.dpf_Pa = cols[5].at(i);
        r.dpm_Pa = cols[6].at(i);
        r.p_abs_MPa = cols[7].at(i);
        r.p_g_MPa = cols[8].at(i);
        r.dp_MPa = cols[9].at(i);
        d.rows.append(r);
    }
    if (!readIntDataset1D(group, "segment_cavitation", &d.rowCavitation)
        || d.rowCavitation.size() != n) {
        d.rowCavitation.clear();
    }
    if (!readIntDataset1D(group, "segment_external_pressure", &d.rowExternalPressure)
        || d.rowExternalPressure.size() != n) {
        d.rowExternalPressure.clear();
    }
    return true;
}

} // namespace PVProj
