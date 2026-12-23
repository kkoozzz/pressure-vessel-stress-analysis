#pragma once

#include "PVHDF5AdaptorBase.h"

namespace PVProj {

// /mesh：attrs h_mm/radial_layers/element_type/nodes_per_element
//        datasets nodes[N,3]、node_ids[N]、elements[M,W]、element_ids[M]、
//                 inner_faces[F,2]（可空）、end_faces[E,2]（可空）
class PVMeshAdaptor : public PVHDF5AdaptorBase
{
public:
    explicit PVMeshAdaptor(MeshData *data);
    bool writeData(H5::Group &group, ProjectIoResult &res) override;
    bool readData(const H5::Group &group, ProjectIoResult &res) override;

private:
    MeshData *m_data;
};

} // namespace PVProj
