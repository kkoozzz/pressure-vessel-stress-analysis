#pragma once

#include "PVHDF5AdaptorBase.h"

namespace PVProj {

// /material：子组名 = 材料名，attrs E_MPa/nu/density_t_mm3/allowable_MPa/allowable_source/name
class PVMaterialAdaptor : public PVHDF5AdaptorBase
{
public:
    explicit PVMaterialAdaptor(MaterialData *data);
    bool writeData(H5::Group &group, ProjectIoResult &res) override;
    bool readData(const H5::Group &group, ProjectIoResult &res) override;

private:
    MaterialData *m_data;
};

} // namespace PVProj
