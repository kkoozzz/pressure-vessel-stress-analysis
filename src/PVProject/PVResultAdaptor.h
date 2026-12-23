#pragma once

#include "PVHDF5AdaptorBase.h"

namespace PVProj {

// /result：attrs job_name/solver_name/solver_version/analysis_type/finished_utc/frd_sha256/
//                   max_sigma_eq_MPa/max_deflection_mm/conclusion/warnings
//          step0/{displacement[N,3], sigma_eq[N], sigma_theta[N], sigma_z[N]}
//          step0/linearization/<path_id>/{s_mm, sigma_m_MPa, sigma_b_MPa}（可选，V2.0）
class PVResultAdaptor : public PVHDF5AdaptorBase
{
public:
    explicit PVResultAdaptor(ResultData *data);
    bool writeData(H5::Group &group, ProjectIoResult &res) override;
    bool readData(const H5::Group &group, ProjectIoResult &res) override;

private:
    ResultData *m_data;
};

} // namespace PVProj
