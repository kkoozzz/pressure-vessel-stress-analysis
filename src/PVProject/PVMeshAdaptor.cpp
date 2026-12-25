#include "PVMeshAdaptor.h"

namespace PVProj {

PVMeshAdaptor::PVMeshAdaptor(MeshData *data)
    : PVHDF5AdaptorBase(QStringLiteral("mesh"), QStringLiteral("mm")), m_data(data)
{
}

bool PVMeshAdaptor::writeData(H5::Group &group, ProjectIoResult &res)
{
    Q_UNUSED(res);
    const MeshData &d = *m_data;
    writeDoubleAttr(group, "h_mm", d.h_mm);
    writeIntAttr(group, "radial_layers", d.radialLayers);
    writeStringAttr(group, "element_type", d.elementType, 32);
    writeIntAttr(group, "nodes_per_element", d.nodesPerElement);

    // 网格质量摘要（V2-P0-06；旧文件无此组属性时读取回退 available=false）
    writeIntAttr(group, "quality_available", d.quality.available ? 1 : 0);
    if (d.quality.available) {
        writeIntAttr(group, "quality_passed", d.quality.passed ? 1 : 0);
        writeIntAttr(group, "quality_element_count", d.quality.elementCount);
        writeIntAttr(group, "quality_degenerate", d.quality.degenerate);
        writeDoubleAttr(group, "quality_min_volume", d.quality.minVolume);
        writeDoubleAttr(group, "quality_max_aspect_ratio", d.quality.maxAspectRatio);
        writeDoubleAttr(group, "quality_max_skewness", d.quality.maxSkewness);
        writeDoubleAttr(group, "quality_min_jacobian", d.quality.minJacobian);
    }

    if (!d.nodes.isEmpty())
        writeDoubleDataset2D(group, "nodes", d.nodes, d.nodeCount(), 3);
    if (!d.nodeIds.isEmpty())
        writeIntDataset1D(group, "node_ids", d.nodeIds);
    if (!d.elements.isEmpty()) {
        writeIntDataset2D(group, "elements", d.elements, d.elementCount(), d.elementWidth());
    }
    if (!d.elementIds.isEmpty())
        writeIntDataset1D(group, "element_ids", d.elementIds);
    if (!d.innerFaces.isEmpty())
        writeIntDataset2D(group, "inner_faces", d.innerFaces, d.innerFaces.size() / 2, 2);
    if (!d.endFaces.isEmpty())
        writeIntDataset2D(group, "end_faces", d.endFaces, d.endFaces.size() / 2, 2);
    return true;
}

bool PVMeshAdaptor::readData(const H5::Group &group, ProjectIoResult &res)
{
    MeshData &d = *m_data;
    d = MeshData();

    readDoubleAttr(group, "h_mm", &d.h_mm);
    readIntAttr(group, "radial_layers", &d.radialLayers);
    bool typeOk = false;
    const QString type = readStringAttr(group, "element_type", &typeOk);
    if (typeOk && !type.isEmpty())
        d.elementType = type;
    if (!readIntAttr(group, "nodes_per_element", &d.nodesPerElement))
        d.nodesPerElement = (d.elementType == QLatin1String("C3D10")) ? 10 : 8;

    int qualityAvailable = 0;
    if (readIntAttr(group, "quality_available", &qualityAvailable) && qualityAvailable != 0) {
        d.quality.available = true;
        int passed = 0;
        readIntAttr(group, "quality_passed", &passed);
        d.quality.passed = (passed != 0);
        readIntAttr(group, "quality_element_count", &d.quality.elementCount);
        readIntAttr(group, "quality_degenerate", &d.quality.degenerate);
        readDoubleAttr(group, "quality_min_volume", &d.quality.minVolume);
        readDoubleAttr(group, "quality_max_aspect_ratio", &d.quality.maxAspectRatio);
        readDoubleAttr(group, "quality_max_skewness", &d.quality.maxSkewness);
        readDoubleAttr(group, "quality_min_jacobian", &d.quality.minJacobian);
    }

    int rows = 0;
    int cols = 0;
    const bool hasNodes = group.nameExists("nodes");
    const bool hasNodeIds = group.nameExists("node_ids");
    const bool hasElements = group.nameExists("elements");
    const bool hasElementIds = group.nameExists("element_ids");
    if (!hasNodes && !hasNodeIds && !hasElements && !hasElementIds) {
        // 仅建组、尚未划网格：允许空网格（六个组仍齐全）
        return true;
    }
    if (!readDoubleDataset2D(group, "nodes", &d.nodes, &rows, &cols) || cols != 3) {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/mesh 缺少 nodes 数据集或列数不为 3（PV-E012）"));
        return false;
    }
    if (!readIntDataset1D(group, "node_ids", &d.nodeIds)) {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/mesh 缺少 node_ids 数据集（PV-E012）"));
        return false;
    }
    if (d.nodeIds.size() != rows) {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/mesh nodes 行数(%1)与 node_ids 长度(%2)不一致（PV-E012）")
                     .arg(rows)
                     .arg(d.nodeIds.size()));
        return false;
    }

    if (!readIntDataset2D(group, "elements", &d.elements, &rows, &cols)) {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/mesh 缺少 elements 数据集（PV-E012）"));
        return false;
    }
    if (cols < 4) {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/mesh/elements 列宽 %1 小于 4（PV-E012）").arg(cols));
        return false;
    }

    if (!readIntDataset1D(group, "element_ids", &d.elementIds)) {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/mesh 缺少 element_ids 数据集（PV-E012）"));
        return false;
    }
    if (d.elementIds.size() != rows) {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/mesh elements 行数(%1)与 element_ids 长度(%2)不一致（PV-E012）")
                     .arg(rows)
                     .arg(d.elementIds.size()));
        return false;
    }

    // 面组可空（无内压面/端面时允许缺省）
    int fRows = 0;
    int fCols = 0;
    if (readIntDataset2D(group, "inner_faces", &d.innerFaces, &fRows, &fCols)) {
        if (fCols != 2) {
            setError(res, ProjectError::Incompatible,
                     QStringLiteral("/mesh/inner_faces 列数应为 2（PV-E012）"));
            return false;
        }
    }
    if (readIntDataset2D(group, "end_faces", &d.endFaces, &fRows, &fCols)) {
        if (fCols != 2) {
            setError(res, ProjectError::Incompatible,
                     QStringLiteral("/mesh/end_faces 列数应为 2（PV-E012）"));
            return false;
        }
    }
    return true;
}

} // namespace PVProj
