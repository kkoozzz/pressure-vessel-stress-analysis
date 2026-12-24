#pragma once

#include "PVPostTypes.h"

#include <QVector>

// PVMesh：后处理三维网格数据（与界面/渲染无关）
// 支持：
//   1) Gmsh ASCII .msh（v2.2 / v4.1，四面体 type 4/11、六面体 type 5/17）
//   2) CalculiX/Abaqus .inp（*NODE + *ELEMENT, TYPE=C3D4/C3D10/C3D8/C3D20）
//   3) 结构化直管节点云自动生成全四面体网格（无网格文件时的回退显示网格）
// 读取/解析失败统一返回 PV-E007（PostError::ResultCorrupt）。

namespace PV {

enum class PostMeshCellType {
    Tet4 = 0, // 4 节点一阶四面体（VTK_TETRA）
    Tet10,    // 10 节点二阶四面体（VTK_QUADRATIC_TETRA）
    Hex8,     // 8 节点一阶六面体（VTK_HEXAHEDRON）
    Hex20     // 20 节点二阶六面体（VTK_QUADRATIC_HEXAHEDRON）
};

struct PostMeshNode {
    int id = 0;
    double x = 0.0, y = 0.0, z = 0.0; // mm
};

struct PostMeshCell {
    PostMeshCellType type = PostMeshCellType::Tet4;
    QVector<int> nodes; // 0-based indices into PostMeshData::nodes
};

struct PostMeshData {
    QString sourcePath;
    QVector<PostMeshNode> nodes;
    QVector<PostMeshCell> cells;

    bool valid() const { return !nodes.isEmpty() && !cells.isEmpty(); }
    int tetraCount() const;
    int hexCount() const;
};

// 按后缀读取 .msh / .inp
PostStatus readMeshFile(const QString &path, PostMeshData &out);
PostStatus readGmshFile(const QString &path, PostMeshData &out);
PostStatus readInpFile(const QString &path, PostMeshData &out);

// 由结果节点自动识别“直管结构化节点云（径向层 × 周向 × 轴向）”，
// 每个六面体单元按 6 个四面体剖分，生成可用于 VTK 三维表面云图的全四面体网格。
// 识别失败返回 false（out 不保证有效）。
bool buildAutoPipeMesh(const QVector<NodeResult> &nodes, PostMeshData &out);

} // namespace PV