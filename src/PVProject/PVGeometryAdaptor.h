#pragma once

#include "PVHDF5AdaptorBase.h"

namespace PVProj {

// /geometry：attrs D_mm/t_mm/L_mm + segments[N,4](D,t,L,z) + fittings[N,3](angle_deg,Rb_mm,zeta)
//          + attr fitting_types（type 以 '|' 连接，FITTING.type 的取值仅 elbow/tee，不含分隔符）
class PVGeometryAdaptor : public PVHDF5AdaptorBase
{
public:
    explicit PVGeometryAdaptor(GeometryData *data);
    bool writeData(H5::Group &group, ProjectIoResult &res) override;
    bool readData(const H5::Group &group, ProjectIoResult &res) override;

private:
    GeometryData *m_data;
};

} // namespace PVProj
