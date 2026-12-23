#pragma once

#include "PVHDF5AdaptorBase.h"

namespace PVProj {

// /pressure：列数据集 seg(int32)/x_m/z_m/v_mps/Re/lambda/dpf_Pa/dpm_Pa/p_abs_MPa/p_g_MPa/dp_MPa
//            + attrs p_ext_MPa、cavitation、external_pressure（与 pressure_<job>.csv 一一对应）
class PVPressureAdaptor : public PVHDF5AdaptorBase
{
public:
    explicit PVPressureAdaptor(PressureData *data);
    bool writeData(H5::Group &group, ProjectIoResult &res) override;
    bool readData(const H5::Group &group, ProjectIoResult &res) override;

private:
    PressureData *m_data;
    static const char *const kColumns[11];
};

} // namespace PVProj
