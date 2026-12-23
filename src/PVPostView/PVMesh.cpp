#include "PVMesh.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace PV {

namespace {

constexpr double kPi = 3.14159265358979323846;

PostStatus meshFail(const QString &detail)
{
    return PostStatus::fail(
        PostError::ResultCorrupt,
        QStringLiteral("结果文件不完整，无法显示云图，请重新求解（%1）").arg(detail));
}

QStringList splitFields(const QString &line)
{
    QString s = line;
    s.replace(QLatin1Char(','), QLatin1Char(' '));
    return s.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

// Gmsh 单元类型 -> 内部单元类型 / 节点数
bool gmshCellType(int gmshType, PostMeshCellType &type, int &nodeCount)
{
    switch (gmshType) {
    case 4: // 4-node tetrahedron
        type = PostMeshCellType::Tet4;
        nodeCount = 4;
        return true;
    case 11: // 10-node tetrahedron
        type = PostMeshCellType::Tet10;
        nodeCount = 10;
        return true;
    case 5: // 8-node hexahedron
        type = PostMeshCellType::Hex8;
        nodeCount = 8;
        return true;
    case 17: // 20-node hexahedron
        type = PostMeshCellType::Hex20;
        nodeCount = 20;
        return true;
    default:
        return false;
    }
}

PostStatus readGmshV2(const QStringList &lines, PostMeshData &out)
{
    const int nodeStart = lines.indexOf(QStringLiteral("$Nodes"));
    const int elemStart = lines.indexOf(QStringLiteral("$Elements"));
    if (nodeStart < 0 || nodeStart + 1 >= lines.size())
        return meshFail(QStringLiteral("Gmsh 文件缺少 $Nodes 段"));
    if (elemStart < 0 || elemStart + 1 >= lines.size())
        return meshFail(QStringLiteral("Gmsh 文件缺少 $Elements 段"));

    bool okCount = false;
    const int nodeCount = lines.at(nodeStart + 1).trimmed().toInt(&okCount);
    if (!okCount || nodeCount <= 0 || nodeStart + 2 + nodeCount > lines.size())
        return meshFail(QStringLiteral("Gmsh $Nodes 节点数无效"));

    QHash<int, int> idToIndex;
    out.nodes.clear();
    out.nodes.reserve(nodeCount);
    for (int k = 0; k < nodeCount; ++k) {
        const QStringList f = splitFields(lines.at(nodeStart + 2 + k));
        if (f.size() < 4)
            return meshFail(QStringLiteral("Gmsh 节点行格式错误（第 %1 行）").arg(nodeStart + 3 + k));
        bool okId = false, okX = false, okY = false, okZ = false;
        PostMeshNode n;
        n.id = f.at(0).toInt(&okId);
        n.x = f.at(1).toDouble(&okX);
        n.y = f.at(2).toDouble(&okY);
        n.z = f.at(3).toDouble(&okZ);
        if (!okId || !okX || !okY || !okZ)
            return meshFail(QStringLiteral("Gmsh 节点行含无效数值（第 %1 行）").arg(nodeStart + 3 + k));
        idToIndex.insert(n.id, out.nodes.size());
        out.nodes.append(n);
    }

    const int elemCount = lines.at(elemStart + 1).trimmed().toInt(&okCount);
    if (!okCount || elemCount < 0 || elemStart + 2 + elemCount > lines.size())
        return meshFail(QStringLiteral("Gmsh $Elements 单元数无效"));

    out.cells.clear();
    QSet<int> seenElm;
    for (int k = 0; k < elemCount; ++k) {
        const QStringList f = splitFields(lines.at(elemStart + 2 + k));
        if (f.size() < 3)
            return meshFail(QStringLiteral("Gmsh 单元行格式错误（第 %1 行）").arg(elemStart + 3 + k));
        bool okElm = false, okType = false, okTags = false;
        const int elmId = f.at(0).toInt(&okElm);
        const int gtype = f.at(1).toInt(&okType);
        const int ntags = f.at(2).toInt(&okTags);
        if (!okElm || !okType || !okTags || ntags < 0)
            return meshFail(QStringLiteral("Gmsh 单元行含无效字段（第 %1 行）").arg(elemStart + 3 + k));
        if (seenElm.contains(elmId))
            return meshFail(QStringLiteral("Gmsh 单元号重复：%1").arg(elmId));
        seenElm.insert(elmId);

        PostMeshCellType ctype = PostMeshCellType::Tet4;
        int need = 0;
        if (!gmshCellType(gtype, ctype, need))
            continue; // 跳过线/面等非体单元
        const int base = 3 + ntags;
        if (f.size() < base + need)
            return meshFail(QStringLiteral("Gmsh 单元节点数不足（第 %1 行）").arg(elemStart + 3 + k));
        PostMeshCell cell;
        cell.type = ctype;
        cell.nodes.reserve(need);
        for (int j = 0; j < need; ++j) {
            bool okNode = false;
            const int nid = f.at(base + j).toInt(&okNode);
            if (!okNode || !idToIndex.contains(nid))
                return meshFail(QStringLiteral("Gmsh 单元引用了不存在的节点 %1").arg(nid));
            cell.nodes.append(idToIndex.value(nid));
        }
        out.cells.append(cell);
    }
    if (out.cells.isEmpty())
        return meshFail(QStringLiteral("Gmsh 文件不含四面体/六面体单元"));
    out.sourcePath = QString();
    return PostStatus::success();
}

PostStatus readGmshV4(const QStringList &lines, PostMeshData &out)
{
    const int nodeStart = lines.indexOf(QStringLiteral("$Nodes"));
    const int elemStart = lines.indexOf(QStringLiteral("$Elements"));
    if (nodeStart < 0 || nodeStart + 1 >= lines.size())
        return meshFail(QStringLiteral("Gmsh 文件缺少 $Nodes 段"));
    if (elemStart < 0 || elemStart + 1 >= lines.size())
        return meshFail(QStringLiteral("Gmsh 文件缺少 $Elements 段"));

    const QStringList nh = splitFields(lines.at(nodeStart + 1));
    if (nh.size() < 4)
        return meshFail(QStringLiteral("Gmsh v4 $Nodes 头格式错误"));
    bool okBlocks = false, okNodes = false;
    const int nodeBlocks = nh.at(0).toInt(&okBlocks);
    const int nodeCount = nh.at(1).toInt(&okNodes);
    if (!okBlocks || !okNodes || nodeBlocks <= 0 || nodeCount <= 0)
        return meshFail(QStringLiteral("Gmsh v4 $Nodes 数量无效"));

    int li = nodeStart + 2;
    QVector<int> orderedIds;
    orderedIds.reserve(nodeCount);
    for (int b = 0; b < nodeBlocks; ++b) {
        if (li >= lines.size())
            return meshFail(QStringLiteral("Gmsh v4 节点块被截断"));
        const QStringList bh = splitFields(lines.at(li++));
        if (bh.size() < 4)
            return meshFail(QStringLiteral("Gmsh v4 节点块头格式错误"));
        bool okInBlock = false;
        const int nInBlock = bh.at(3).toInt(&okInBlock);
        if (!okInBlock || nInBlock < 0)
            return meshFail(QStringLiteral("Gmsh v4 节点块数量无效"));
        int got = 0;
        while (got < nInBlock && li < lines.size()) {
            const QStringList idFields = splitFields(lines.at(li++));
            for (const QString &tok : idFields) {
                if (got >= nInBlock)
                    break;
                bool okId = false;
                const int id = tok.toInt(&okId);
                if (!okId)
                    return meshFail(QStringLiteral("Gmsh v4 节点编号无效"));
                orderedIds.append(id);
                ++got;
            }
        }
        if (got != nInBlock)
            return meshFail(QStringLiteral("Gmsh v4 节点块被截断"));
    }
    if (orderedIds.size() != nodeCount)
        return meshFail(QStringLiteral("Gmsh v4 节点总数与头不一致"));

    QHash<int, int> idToIndex;
    out.nodes.clear();
    out.nodes.reserve(nodeCount);
    int gotCoords = 0;
    while (gotCoords < nodeCount && li < lines.size()) {
        const QStringList cf = splitFields(lines.at(li++));
        if (cf.isEmpty())
            continue;
        if (cf.size() < 3)
            return meshFail(QStringLiteral("Gmsh v4 节点坐标行格式错误"));
        bool okX = false, okY = false, okZ = false;
        PostMeshNode n;
        n.id = orderedIds.at(gotCoords);
        n.x = cf.at(0).toDouble(&okX);
        n.y = cf.at(1).toDouble(&okY);
        n.z = cf.at(2).toDouble(&okZ);
        if (!okX || !okY || !okZ)
            return meshFail(QStringLiteral("Gmsh v4 节点坐标含无效数值"));
        idToIndex.insert(n.id, out.nodes.size());
        out.nodes.append(n);
        ++gotCoords;
    }
    if (gotCoords != nodeCount)
        return meshFail(QStringLiteral("Gmsh v4 节点坐标被截断"));

    const QStringList eh = splitFields(lines.at(elemStart + 1));
    if (eh.size() < 4)
        return meshFail(QStringLiteral("Gmsh v4 $Elements 头格式错误"));
    bool okEB = false, okEN = false;
    const int elemBlocks = eh.at(0).toInt(&okEB);
    const int elemCount = eh.at(1).toInt(&okEN);
    if (!okEB || !okEN || elemBlocks <= 0 || elemCount <= 0)
        return meshFail(QStringLiteral("Gmsh v4 $Elements 数量无效"));

    int ei = elemStart + 2;
    out.cells.clear();
    for (int b = 0; b < elemBlocks; ++b) {
        if (ei >= lines.size())
            return meshFail(QStringLiteral("Gmsh v4 单元块被截断"));
        const QStringList bh = splitFields(lines.at(ei++));
        if (bh.size() < 4)
            return meshFail(QStringLiteral("Gmsh v4 单元块头格式错误"));
        bool okT = false, okN = false;
        const int gtype = bh.at(2).toInt(&okT);
        const int nInBlock = bh.at(3).toInt(&okN);
        if (!okT || !okN || nInBlock < 0)
            return meshFail(QStringLiteral("Gmsh v4 单元块头含无效字段"));

        PostMeshCellType ctype = PostMeshCellType::Tet4;
        int need = 0;
        const bool known = gmshCellType(gtype, ctype, need);
        for (int k = 0; k < nInBlock; ++k) {
            if (ei >= lines.size())
                return meshFail(QStringLiteral("Gmsh v4 单元行被截断"));
            const QStringList f = splitFields(lines.at(ei++));
            if (!known)
                continue; // 跳过非体单元
            if (f.size() < 1 + need)
                return meshFail(QStringLiteral("Gmsh v4 单元节点数不足"));
            PostMeshCell cell;
            cell.type = ctype;
            cell.nodes.reserve(need);
            for (int j = 0; j < need; ++j) {
                bool okNode = false;
                const int nid = f.at(1 + j).toInt(&okNode);
                if (!okNode || !idToIndex.contains(nid))
                    return meshFail(QStringLiteral("Gmsh v4 单元引用了不存在的节点 %1").arg(nid));
                cell.nodes.append(idToIndex.value(nid));
            }
            out.cells.append(cell);
        }
    }
    if (out.cells.isEmpty())
        return meshFail(QStringLiteral("Gmsh 文件不含四面体/六面体单元"));
    return PostStatus::success();
}

bool inpCellType(const QString &typeUpper, PostMeshCellType &type, int &nodeCount)
{
    if (typeUpper == QLatin1String("C3D4") || typeUpper == QLatin1String("C3D4T")) {
        type = PostMeshCellType::Tet4;
        nodeCount = 4;
        return true;
    }
    if (typeUpper == QLatin1String("C3D10") || typeUpper == QLatin1String("C3D10T")
        || typeUpper == QLatin1String("C3D10M")) {
        type = PostMeshCellType::Tet10;
        nodeCount = 10;
        return true;
    }
    if (typeUpper == QLatin1String("C3D8") || typeUpper == QLatin1String("C3D8R")
        || typeUpper == QLatin1String("C3D8I")) {
        type = PostMeshCellType::Hex8;
        nodeCount = 8;
        return true;
    }
    if (typeUpper == QLatin1String("C3D20") || typeUpper == QLatin1String("C3D20R")) {
        type = PostMeshCellType::Hex20;
        nodeCount = 20;
        return true;
    }
    return false;
}

} // namespace

int PostMeshData::tetraCount() const
{
    int n = 0;
    for (const PostMeshCell &c : cells) {
        if (c.type == PostMeshCellType::Tet4 || c.type == PostMeshCellType::Tet10)
            ++n;
    }
    return n;
}

int PostMeshData::hexCount() const
{
    int n = 0;
    for (const PostMeshCell &c : cells) {
        if (c.type == PostMeshCellType::Hex8 || c.type == PostMeshCellType::Hex20)
            ++n;
    }
    return n;
}

PostStatus readGmshFile(const QString &path, PostMeshData &out)
{
    out = PostMeshData();
    if (path.isEmpty())
        return meshFail(QStringLiteral("网格文件路径为空"));
    const QFileInfo info(path);
    if (!info.exists())
        return meshFail(QStringLiteral("网格文件不存在：%1").arg(info.fileName()));

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return meshFail(QStringLiteral("无法打开网格文件：%1").arg(info.fileName()));
    QByteArray raw = file.readAll();
    file.close();
    if (raw.isEmpty())
        return meshFail(QStringLiteral("网格文件为空：%1").arg(info.fileName()));
    if (raw.startsWith("\xEF\xBB\xBF"))
        raw.remove(0, 3);

    const QStringList lines = QString::fromUtf8(raw).split(QLatin1Char('\n'));
    QStringList trimmed;
    trimmed.reserve(lines.size());
    for (const QString &ln : lines)
        trimmed.append(ln.trimmed());

    const int fmt = trimmed.indexOf(QStringLiteral("$MeshFormat"));
    if (fmt < 0 || fmt + 1 >= trimmed.size())
        return meshFail(QStringLiteral("不是 Gmsh 网格文件（缺少 $MeshFormat）"));
    const QStringList fh = splitFields(trimmed.at(fmt + 1));
    if (fh.isEmpty())
        return meshFail(QStringLiteral("Gmsh 文件头为空"));
    bool okVer = false;
    const double version = fh.at(0).toDouble(&okVer);
    if (!okVer)
        return meshFail(QStringLiteral("Gmsh 版本号无效"));

    const PostStatus st = (version >= 4.0) ? readGmshV4(trimmed, out) : readGmshV2(trimmed, out);
    if (!st.ok())
        return st;
    out.sourcePath = path;
    return PostStatus::success();
}

PostStatus readInpFile(const QString &path, PostMeshData &out)
{
    out = PostMeshData();
    if (path.isEmpty())
        return meshFail(QStringLiteral("网格文件路径为空"));
    const QFileInfo info(path);
    if (!info.exists())
        return meshFail(QStringLiteral("网格文件不存在：%1").arg(info.fileName()));

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return meshFail(QStringLiteral("无法打开网格文件：%1").arg(info.fileName()));
    QByteArray raw = file.readAll();
    file.close();
    if (raw.isEmpty())
        return meshFail(QStringLiteral("网格文件为空：%1").arg(info.fileName()));
    if (raw.startsWith("\xEF\xBB\xBF"))
        raw.remove(0, 3);

    const QStringList lines = QString::fromUtf8(raw).split(QLatin1Char('\n'));

    struct RawCell {
        PostMeshCellType type = PostMeshCellType::Tet4;
        QVector<int> nodeIds;
    };

    enum State { None, Nodes, Elements };
    State state = None;
    PostMeshCellType currentType = PostMeshCellType::Tet4;
    int currentNeed = 0;
    bool currentTypeValid = false;
    QVector<int> pending;
    QVector<RawCell> rawCells;
    QHash<int, int> idToIndex;

    for (const QString &rawLine : lines) {
        const QString ln = rawLine.trimmed();
        if (ln.isEmpty() || ln.startsWith(QLatin1String("**")))
            continue;
        if (ln.startsWith(QLatin1Char('*'))) {
            const QString upper = ln.toUpper();
            if (upper.startsWith(QLatin1String("*NODE"))) {
                state = Nodes;
            } else if (upper.startsWith(QLatin1String("*ELEMENT"))) {
                state = Elements;
                pending.clear();
                currentTypeValid = false;
                const int typePos = upper.indexOf(QLatin1String("TYPE="));
                if (typePos >= 0) {
                    QString typeName = upper.mid(typePos + 5);
                    const int comma = typeName.indexOf(QLatin1Char(','));
                    if (comma >= 0)
                        typeName = typeName.left(comma);
                    typeName = typeName.trimmed();
                    currentTypeValid = inpCellType(typeName, currentType, currentNeed);
                }
            } else {
                state = None;
            }
            continue;
        }

        if (state == Nodes) {
            const QStringList f = splitFields(ln);
            if (f.size() < 4)
                continue;
            bool okId = false, okX = false, okY = false, okZ = false;
            PostMeshNode n;
            n.id = f.at(0).toInt(&okId);
            n.x = f.at(1).toDouble(&okX);
            n.y = f.at(2).toDouble(&okY);
            n.z = f.at(3).toDouble(&okZ);
            if (!okId || !okX || !okY || !okZ)
                return meshFail(QStringLiteral("INP 节点行含无效数值：%1").arg(ln.left(60)));
            if (idToIndex.contains(n.id))
                return meshFail(QStringLiteral("INP 节点号重复：%1").arg(n.id));
            idToIndex.insert(n.id, out.nodes.size());
            out.nodes.append(n);
        } else if (state == Elements && currentTypeValid) {
            const QStringList f = splitFields(ln);
            for (const QString &tok : f) {
                bool ok = false;
                const int v = tok.toInt(&ok);
                if (ok)
                    pending.append(v);
            }
            while (pending.size() >= 1 + currentNeed) {
                RawCell rc;
                rc.type = currentType;
                rc.nodeIds.reserve(currentNeed);
                for (int j = 0; j < currentNeed; ++j)
                    rc.nodeIds.append(pending.at(1 + j));
                rawCells.append(rc);
                pending.remove(0, 1 + currentNeed);
            }
        }
    }

    if (out.nodes.isEmpty())
        return meshFail(QStringLiteral("INP 文件没有 *NODE 节点"));
    if (rawCells.isEmpty())
        return meshFail(QStringLiteral("INP 文件没有 C3D4/C3D10/C3D8/C3D20 体单元"));

    out.cells.clear();
    out.cells.reserve(rawCells.size());
    for (const RawCell &rc : rawCells) {
        PostMeshCell cell;
        cell.type = rc.type;
        cell.nodes.reserve(rc.nodeIds.size());
        bool okCell = true;
        for (int nid : rc.nodeIds) {
            if (!idToIndex.contains(nid)) {
                okCell = false;
                break;
            }
            cell.nodes.append(idToIndex.value(nid));
        }
        if (okCell)
            out.cells.append(cell);
    }
    if (out.cells.isEmpty())
        return meshFail(QStringLiteral("INP 单元引用的节点不存在"));
    out.sourcePath = path;
    return PostStatus::success();
}

PostStatus readMeshFile(const QString &path, PostMeshData &out)
{
    out = PostMeshData();
    if (path.isEmpty())
        return meshFail(QStringLiteral("网格文件路径为空"));
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("msh"))
        return readGmshFile(path, out);
    if (suffix == QLatin1String("inp"))
        return readInpFile(path, out);
    return meshFail(QStringLiteral("不支持的网格格式 .%1（支持 .msh / .inp）").arg(suffix));
}

bool buildAutoPipeMesh(const QVector<NodeResult> &nodes, PostMeshData &out)
{
    out = PostMeshData();
    if (nodes.size() < 8)
        return false;

    // 1) 聚类唯一半径与轴向坐标
    double maxR = 0.0;
    for (const NodeResult &n : nodes)
        maxR = std::max(maxR, n.radius());
    if (maxR <= 0.0)
        return false;
    const double rTol = std::max(1e-4, maxR * 1e-4);

    QVector<double> rVals;
    rVals.reserve(nodes.size());
    for (const NodeResult &n : nodes)
        rVals.append(n.radius());
    std::sort(rVals.begin(), rVals.end());
    QVector<double> radii;
    for (double r : rVals) {
        if (radii.isEmpty() || r - radii.last() > rTol)
            radii.append(r);
    }

    QVector<double> zVals;
    zVals.reserve(nodes.size());
    for (const NodeResult &n : nodes)
        zVals.append(n.z);
    std::sort(zVals.begin(), zVals.end());
    const double zRange = zVals.last() - zVals.first();
    if (zRange <= 0.0)
        return false;
    const double zTol = std::max(1e-4, zRange * 1e-5);
    QVector<double> zs;
    for (double z : zVals) {
        if (zs.isEmpty() || z - zs.last() > zTol)
            zs.append(z);
    }

    const int nr = radii.size();
    const int nz = zs.size();
    if (nr < 2 || nz < 2)
        return false;
    if (nodes.size() % (nr * nz) != 0)
        return false;
    const int nth = nodes.size() / (nr * nz);
    if (nth < 3)
        return false;

    auto nearestIndex = [](const QVector<double> &vals, double v) -> int {
        int best = 0;
        double bestDist = std::fabs(vals.at(0) - v);
        for (int i = 1; i < vals.size(); ++i) {
            const double d = std::fabs(vals.at(i) - v);
            if (d < bestDist) {
                bestDist = d;
                best = i;
            }
        }
        return best;
    };

    // 2) 节点 -> 结构化网格索引 (iz, ir, it)
    QHash<qint64, int> grid;
    grid.reserve(nodes.size());
    out.nodes.clear();
    out.nodes.reserve(nodes.size());
    for (int i = 0; i < nodes.size(); ++i) {
        const NodeResult &n = nodes.at(i);
        const int ir = nearestIndex(radii, n.radius());
        const int iz = nearestIndex(zs, n.z);
        double th = std::atan2(n.y, n.x);
        if (th < 0.0)
            th += 2.0 * kPi;
        int it = static_cast<int>(std::floor(th / (2.0 * kPi) * nth + 0.5)) % nth;
        if (it < 0)
            it += nth;
        const qint64 key = (static_cast<qint64>(iz) * nr + ir) * nth + it;
        if (grid.contains(key))
            return false; // 不是规则结构化直管节点云
        grid.insert(key, i);
        PostMeshNode mn;
        mn.id = n.nodeId;
        mn.x = n.x;
        mn.y = n.y;
        mn.z = n.z;
        out.nodes.append(mn);
    }
    if (grid.size() != nodes.size())
        return false;

    // 3) 每个六面体按 6 个四面体剖分（绕体对角线 0-6）
    static const int tetSplit[6][4] = {{0, 1, 2, 6}, {0, 2, 3, 6}, {0, 3, 7, 6},
                                       {0, 7, 4, 6}, {0, 4, 5, 6}, {0, 5, 1, 6}};
    out.cells.clear();
    out.cells.reserve((nz - 1) * (nr - 1) * nth * 6);
    for (int iz = 0; iz < nz - 1; ++iz) {
        for (int ir = 0; ir < nr - 1; ++ir) {
            for (int it = 0; it < nth; ++it) {
                const int itn = (it + 1) % nth;
                auto nodeAt = [&](int zz, int rr, int tt) -> int {
                    const qint64 key = (static_cast<qint64>(zz) * nr + rr) * nth + tt;
                    return grid.value(key, -1);
                };
                const int c[8] = {
                    nodeAt(iz, ir, it),       nodeAt(iz, ir + 1, it),
                    nodeAt(iz, ir + 1, itn),  nodeAt(iz, ir, itn),
                    nodeAt(iz + 1, ir, it),   nodeAt(iz + 1, ir + 1, it),
                    nodeAt(iz + 1, ir + 1, itn), nodeAt(iz + 1, ir, itn)};
                bool ok = true;
                for (int k = 0; k < 8; ++k) {
                    if (c[k] < 0) {
                        ok = false;
                        break;
                    }
                }
                if (!ok)
                    return false;
                for (const auto &t : tetSplit) {
                    PostMeshCell cell;
                    cell.type = PostMeshCellType::Tet4;
                    cell.nodes = {c[t[0]], c[t[1]], c[t[2]], c[t[3]]};
                    out.cells.append(cell);
                }
            }
        }
    }
    out.sourcePath = QStringLiteral("(auto-tet)");
    return !out.cells.isEmpty();
}

} // namespace PV