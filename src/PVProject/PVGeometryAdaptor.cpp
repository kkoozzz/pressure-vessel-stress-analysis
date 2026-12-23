#include "PVGeometryAdaptor.h"

namespace PVProj {

PVGeometryAdaptor::PVGeometryAdaptor(GeometryData *data)
    : PVHDF5AdaptorBase(QStringLiteral("geometry"), QStringLiteral("mm")), m_data(data)
{
}

bool PVGeometryAdaptor::writeData(H5::Group &group, ProjectIoResult &res)
{
    Q_UNUSED(res);
    writeDoubleAttr(group, "D_mm", m_data->D_mm);
    writeDoubleAttr(group, "t_mm", m_data->t_mm);
    writeDoubleAttr(group, "L_mm", m_data->L_mm);

    if (!m_data->segments.isEmpty()) {
        QVector<double> flat;
        flat.reserve(m_data->segments.size() * 4);
        for (const SegmentRow &row : m_data->segments) {
            flat << row.D_mm << row.t_mm << row.L_mm << row.z_mm;
        }
        writeDoubleDataset2D(group, "segments", flat, m_data->segments.size(), 4);
    }

    if (!m_data->fittings.isEmpty()) {
        QVector<double> flat;
        QStringList types;
        flat.reserve(m_data->fittings.size() * 3);
        for (const FittingRow &row : m_data->fittings) {
            flat << row.angleDeg << row.Rb_mm << row.zeta;
            types << row.type;
        }
        writeDoubleDataset2D(group, "fittings", flat, m_data->fittings.size(), 3);
        writeStringAttr(group, "fitting_types", types.join(QLatin1Char('|')), 256);
    }
    return true;
}

bool PVGeometryAdaptor::readData(const H5::Group &group, ProjectIoResult &res)
{
    GeometryData &d = *m_data;
    d = GeometryData();

    bool hasD = readDoubleAttr(group, "D_mm", &d.D_mm);
    bool hasT = readDoubleAttr(group, "t_mm", &d.t_mm);
    bool hasL = readDoubleAttr(group, "L_mm", &d.L_mm);

    QVector<double> flat;
    int rows = 0;
    int cols = 0;
    if (readDoubleDataset2D(group, "segments", &flat, &rows, &cols)) {
        if (cols != 4) {
            setError(res, ProjectError::Incompatible,
                     QStringLiteral("/geometry/segments 列数应为 4，实际 %1（PV-E012）").arg(cols));
            return false;
        }
        for (int i = 0; i < rows; ++i) {
            SegmentRow row;
            row.D_mm = flat[i * 4 + 0];
            row.t_mm = flat[i * 4 + 1];
            row.L_mm = flat[i * 4 + 2];
            row.z_mm = flat[i * 4 + 3];
            d.segments.append(row);
        }
        if (rows > 0 && !hasD) {
            d.D_mm = d.segments[0].D_mm;
            d.t_mm = d.segments[0].t_mm;
            d.L_mm = d.segments[0].L_mm;
        }
    } else if (hasD && hasT && hasL) {
        SegmentRow row;
        row.D_mm = d.D_mm;
        row.t_mm = d.t_mm;
        row.L_mm = d.L_mm;
        row.z_mm = 0.0;
        d.segments.append(row);
    } else {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/geometry 缺少 segments 数据集且无 D_mm/t_mm/L_mm 属性（PV-E012）"));
        return false;
    }

    if (readDoubleDataset2D(group, "fittings", &flat, &rows, &cols)) {
        if (cols != 3) {
            setError(res, ProjectError::Incompatible,
                     QStringLiteral("/geometry/fittings 列数应为 3，实际 %1（PV-E012）").arg(cols));
            return false;
        }
        bool typesOk = false;
        const QStringList types =
            readStringAttr(group, "fitting_types", &typesOk).split(QLatin1Char('|'));
        for (int i = 0; i < rows; ++i) {
            FittingRow row;
            if (typesOk && i < types.size() && !types.at(i).isEmpty())
                row.type = types.at(i);
            row.angleDeg = flat[i * 3 + 0];
            row.Rb_mm = flat[i * 3 + 1];
            row.zeta = flat[i * 3 + 2];
            d.fittings.append(row);
        }
    }
    return true;
}

} // namespace PVProj
