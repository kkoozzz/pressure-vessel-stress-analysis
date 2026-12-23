#pragma once

#include "PVHDF5AdaptorBase.h"

namespace PVProj {

// /fluidcase：纯属性组（字段见接口规范 §5.1，属性名带单位后缀）
class PVFluidCaseAdaptor : public PVHDF5AdaptorBase
{
public:
    explicit PVFluidCaseAdaptor(FluidCaseData *data);
    bool writeData(H5::Group &group, ProjectIoResult &res) override;
    bool readData(const H5::Group &group, ProjectIoResult &res) override;

private:
    FluidCaseData *m_data;
};

} // namespace PVProj
