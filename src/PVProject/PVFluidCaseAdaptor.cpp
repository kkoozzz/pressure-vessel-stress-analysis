#include "PVFluidCaseAdaptor.h"

namespace PVProj {

PVFluidCaseAdaptor::PVFluidCaseAdaptor(FluidCaseData *data)
    : PVHDF5AdaptorBase(QStringLiteral("fluidcase"), QStringLiteral("MPa")), m_data(data)
{
}

bool PVFluidCaseAdaptor::writeData(H5::Group &group, ProjectIoResult &res)
{
    Q_UNUSED(res);
    const FluidCaseData &d = *m_data;
    writeStringAttr(group, "medium", d.medium, 128);
    writeDoubleAttr(group, "T", d.T);
    writeDoubleAttr(group, "rho_kg_m3", d.rho_kg_m3);
    writeDoubleAttr(group, "mu_Pa_s", d.mu_Pa_s);
    writeDoubleAttr(group, "pv_kPa", d.pv_kPa);
    writeDoubleAttr(group, "p_ext_MPa", d.p_ext_MPa);
    writeDoubleAttr(group, "Q_m3_h", d.Q_m3_h);
    writeDoubleAttr(group, "v_m_s", d.v_m_s);
    writeStringAttr(group, "source_type", d.sourceType, 64);
    writeDoubleAttr(group, "source_value", d.sourceValue);
    writeDoubleAttr(group, "Re", d.Re);
    writeStringAttr(group, "regime", d.regime, 32);
    writeDoubleAttr(group, "lambda", d.lambda);
    writeDoubleAttr(group, "delta_pf_Pa", d.delta_pf_Pa);
    writeDoubleAttr(group, "delta_pm_Pa", d.delta_pm_Pa);
    writeDoubleAttr(group, "delta_p_total_Pa", d.delta_p_total_Pa);
    writeBoolAttr(group, "cavitation", d.cavitation);
    writeDoubleAttr(group, "cavitation_margin_MPa", d.cavitation_margin_MPa);
    writeBoolAttr(group, "external_pressure", d.externalPressure);
    writeDoubleAttr(group, "p_abs_min_MPa", d.p_abs_min_MPa);
    writeDoubleAttr(group, "p_min_location_m", d.p_min_location_m);
    return true;
}

bool PVFluidCaseAdaptor::readData(const H5::Group &group, ProjectIoResult &res)
{
    FluidCaseData &d = *m_data;
    d = FluidCaseData();

    d.medium = readStringAttr(group, "medium");
    d.T = 0.0;
    d.rho_kg_m3 = 0.0;
    d.mu_Pa_s = 0.0;
    d.pv_kPa = 0.0;
    d.p_ext_MPa = 0.101325;
    d.Q_m3_h = 0.0;
    d.v_m_s = 0.0;
    d.sourceType.clear();
    d.sourceValue = 0.0;
    d.Re = 0.0;
    d.regime.clear();
    d.lambda = 0.0;
    d.delta_pf_Pa = 0.0;
    d.delta_pm_Pa = 0.0;
    d.delta_p_total_Pa = 0.0;
    d.cavitation = false;
    d.externalPressure = false;
    d.cavitation_margin_MPa = 0.0;
    d.p_abs_min_MPa = 0.0;
    d.p_min_location_m = 0.0;

    readDoubleAttr(group, "T", &d.T);
    readDoubleAttr(group, "rho_kg_m3", &d.rho_kg_m3);
    if (!readDoubleAttr(group, "mu_Pa_s", &d.mu_Pa_s)) {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/fluidcase 缺少 mu_Pa_s 属性（PV-E012）"));
        return false;
    }
    readDoubleAttr(group, "pv_kPa", &d.pv_kPa);
    readDoubleAttr(group, "p_ext_MPa", &d.p_ext_MPa);
    readDoubleAttr(group, "Q_m3_h", &d.Q_m3_h);
    readDoubleAttr(group, "v_m_s", &d.v_m_s);
    d.sourceType = readStringAttr(group, "source_type");
    readDoubleAttr(group, "source_value", &d.sourceValue);
    readDoubleAttr(group, "Re", &d.Re);
    d.regime = readStringAttr(group, "regime");
    readDoubleAttr(group, "lambda", &d.lambda);
    readDoubleAttr(group, "delta_pf_Pa", &d.delta_pf_Pa);
    readDoubleAttr(group, "delta_pm_Pa", &d.delta_pm_Pa);
    readDoubleAttr(group, "delta_p_total_Pa", &d.delta_p_total_Pa);
    readBoolAttr(group, "cavitation", &d.cavitation);
    readDoubleAttr(group, "cavitation_margin_MPa", &d.cavitation_margin_MPa);
    readBoolAttr(group, "external_pressure", &d.externalPressure);
    readDoubleAttr(group, "p_abs_min_MPa", &d.p_abs_min_MPa);
    readDoubleAttr(group, "p_min_location_m", &d.p_min_location_m);
    return true;
}

} // namespace PVProj
