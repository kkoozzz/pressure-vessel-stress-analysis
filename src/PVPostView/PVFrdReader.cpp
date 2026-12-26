#include "PVFrdReader.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMap>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace PV {

namespace {

PostStatus makeCorrupt(const QString &detail)
{
    return PostStatus::fail(
        PostError::ResultCorrupt,
        QStringLiteral("PV-E007 结果文件不完整，无法显示云图，请重新求解（%1）").arg(detail));
}

void accumulateMaxima(PostResultSet &result)
{
    if (result.nodes.isEmpty())
        return;
    if (result.hasPrincipal) {
        // 主应力可为负（三向受压），不能用 0 初始化最大值
        const NodeResult &first = result.nodes.first();
        result.maxSigma1 = first.sigma1;
        result.maxSigma2 = first.sigma2;
        result.maxSigma3 = first.sigma3;
    }
    for (const NodeResult &n : result.nodes) {
        result.maxSigmaEq = std::max(result.maxSigmaEq, n.sigmaEq);
        result.maxSigmaTheta = std::max(result.maxSigmaTheta, n.sigmaTheta);
        result.maxSigmaZ = std::max(result.maxSigmaZ, n.sigmaZ);
        result.maxDisplacement = std::max(result.maxDisplacement, n.displacement());
        if (result.hasPrincipal) {
            result.maxSigma1 = std::max(result.maxSigma1, n.sigma1);
            result.maxSigma2 = std::max(result.maxSigma2, n.sigma2);
            result.maxSigma3 = std::max(result.maxSigma3, n.sigma3);
        }
        if (result.hasReaction)
            result.maxReaction = std::max(result.maxReaction, n.reactionMagnitude());
    }
}

} // namespace

PostStatus readFrdFile(const QString &path, PostResultSet &out)
{
    out = PostResultSet();
    if (path.isEmpty())
        return makeCorrupt(QStringLiteral("结果文件路径为空"));

    const QFileInfo info(path);
    if (!info.exists())
        return makeCorrupt(QStringLiteral("文件不存在：%1").arg(info.fileName()));
    if (info.suffix().compare(QLatin1String("frd"), Qt::CaseInsensitive) != 0)
        return makeCorrupt(QStringLiteral("不支持的 FRD 文件：%1").arg(info.fileName()));

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return makeCorrupt(QStringLiteral("无法打开：%1").arg(info.fileName()));
    const QByteArray raw = file.readAll();
    file.close();
    if (raw.isEmpty())
        return makeCorrupt(QStringLiteral("文件为空：%1").arg(info.fileName()));
    if (raw.contains('\0'))
        return makeCorrupt(QStringLiteral("非 ASCII 文本：%1").arg(info.fileName()));

    const QStringList lines = QString::fromLatin1(raw).split(QLatin1Char('\n'));

    enum class Mode { None, Coordinates, Dataset };
    Mode mode = Mode::None;
    QString datasetName;
    QStringList labels;
    QString currentHeader;
    QString latestHeader;
    QMap<int, QVector<double>> currentRows;
    QMap<int, QVector<double>> coords;
    QMap<QString, QMap<int, QVector<double>>> dispSets;
    QMap<QString, QMap<int, QVector<double>>> stressSets;
    int expected = -1;
    bool terminated = false;

    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);

        if (line.trimmed() == QLatin1String("9999")) {
            terminated = true;
            continue;
        }

        if (line.startsWith(QLatin1String("    2C"))) {
            if (mode != Mode::None)
                return makeCorrupt(QStringLiteral("未闭合的 FRD 数据块"));
            const QStringList parts = line.simplified().split(QLatin1Char(' '));
            bool ok = false;
            const int count = parts.size() > 1 ? parts.at(1).toInt(&ok) : -1;
            if (!ok || count < 0)
                return makeCorrupt(QStringLiteral("2C 头行格式错误"));
            mode = Mode::Coordinates;
            expected = count;
            currentRows.clear();
            continue;
        }

        if (line.startsWith(QLatin1String("  100C"))) {
            if (mode != Mode::None)
                return makeCorrupt(QStringLiteral("未闭合的结果数据集"));
            if (!line.startsWith(QLatin1String("  100CL")))
                return makeCorrupt(QStringLiteral("仅支持 ASCII 长格式 FRD"));
            const QStringList parts = line.simplified().split(QLatin1Char(' '));
            if (parts.size() < 7)
                return makeCorrupt(QStringLiteral("100CL 数据集头行格式错误"));
            bool okTime = false;
            bool okCount = false;
            const double time = parts.at(2).toDouble(&okTime);
            const int count = parts.at(3).toInt(&okCount);
            if (!okTime || !std::isfinite(time) || !okCount || count < 0)
                return makeCorrupt(QStringLiteral("100CL 数据集头行数值无效"));
            currentHeader = parts.at(2) + QLatin1Char('|') + parts.at(parts.size() - 2)
                            + QLatin1Char('|') + parts.at(parts.size() - 1);
            latestHeader = currentHeader;
            expected = count;
            datasetName.clear();
            labels.clear();
            continue;
        }

        if (line.startsWith(QLatin1String(" -4"))) {
            if (mode != Mode::None || currentHeader.isEmpty())
                return makeCorrupt(QStringLiteral("数据集起始行无效"));
            datasetName = line.mid(5, 12).trimmed().section(QLatin1Char(' '), 0, 0);
            mode = Mode::Dataset;
            labels.clear();
            currentRows.clear();
            continue;
        }

        if (line.startsWith(QLatin1String(" -5")) && mode == Mode::Dataset) {
            labels.append(line.mid(5, 8).trimmed());
            continue;
        }

        if (line.startsWith(QLatin1String(" -1"))
            && (mode == Mode::Coordinates
                || (mode == Mode::Dataset
                    && (datasetName == QLatin1String("DISP") || datasetName == QLatin1String("STRESS"))))) {
            bool okNode = false;
            const int node = line.mid(3, 10).toInt(&okNode);
            if (!okNode || node <= 0 || currentRows.contains(node))
                return makeCorrupt(QStringLiteral("节点号无效或重复"));
            QString data = line.mid(13);
            while (data.endsWith(QLatin1Char(' ')) || data.endsWith(QLatin1Char('\t')))
                data.chop(1);
            if (data.isEmpty() || data.size() % 12 != 0 || data.contains(QLatin1Char('*')))
                return makeCorrupt(QStringLiteral("定宽数据行格式错误"));
            QVector<double> values;
            values.reserve(data.size() / 12);
            for (int i = 0; i < data.size(); i += 12) {
                QString field = data.mid(i, 12).trimmed();
                field.replace(QLatin1Char('D'), QLatin1Char('E'));
                field.replace(QLatin1Char('d'), QLatin1Char('e'));
                bool ok = false;
                const double v = field.toDouble(&ok);
                if (!ok || !std::isfinite(v))
                    return makeCorrupt(QStringLiteral("结果数值无效（含非有限值）"));
                values.append(v);
            }
            currentRows.insert(node, values);
            continue;
        }

        if (line.startsWith(QLatin1String(" -2")) && mode == Mode::Dataset
            && (datasetName == QLatin1String("DISP") || datasetName == QLatin1String("STRESS"))) {
            return makeCorrupt(QStringLiteral("DISP/STRESS 数据集出现意外的续行"));
        }

        if (line.startsWith(QLatin1String(" -3")) && mode != Mode::None) {
            if (mode == Mode::Coordinates) {
                if (currentRows.size() != expected)
                    return makeCorrupt(QStringLiteral("网格坐标节点数不完整"));
                for (auto it = currentRows.constBegin(); it != currentRows.constEnd(); ++it) {
                    if (it.value().size() != 3)
                        return makeCorrupt(QStringLiteral("网格坐标分量数错误"));
                }
                coords = currentRows;
            } else if (datasetName == QLatin1String("DISP") || datasetName == QLatin1String("STRESS")) {
                const QStringList required = datasetName == QLatin1String("DISP")
                                                 ? QStringList{QStringLiteral("D1"), QStringLiteral("D2"), QStringLiteral("D3")}
                                                 : QStringList{QStringLiteral("SXX"), QStringLiteral("SYY"), QStringLiteral("SZZ"),
                                                               QStringLiteral("SXY"), QStringLiteral("SYZ"), QStringLiteral("SZX")};
                if (currentRows.size() != expected)
                    return makeCorrupt(QStringLiteral("结果数据集节点数不完整"));
                QVector<int> indices;
                for (const QString &key : required) {
                    const int idx = labels.indexOf(key);
                    if (idx < 0)
                        return makeCorrupt(QStringLiteral("缺少分量标签 %1").arg(key));
                    indices.append(idx);
                }
                int maxIndex = 0;
                for (int idx : indices)
                    maxIndex = std::max(maxIndex, idx);
                QMap<int, QVector<double>> remapped;
                for (auto it = currentRows.constBegin(); it != currentRows.constEnd(); ++it) {
                    const QVector<double> &v = it.value();
                    if (v.size() <= maxIndex)
                        return makeCorrupt(QStringLiteral("结果分量缺失"));
                    QVector<double> row;
                    row.reserve(indices.size());
                    for (int idx : indices)
                        row.append(v.at(idx));
                    remapped.insert(it.key(), row);
                }
                if (datasetName == QLatin1String("DISP"))
                    dispSets.insert(currentHeader, remapped);
                else
                    stressSets.insert(currentHeader, remapped);
            }
            mode = Mode::None;
            continue;
        }
    }

    if (mode != Mode::None)
        return makeCorrupt(QStringLiteral("FRD 文件被截断（数据块未闭合）"));
    if (!terminated)
        return makeCorrupt(QStringLiteral("FRD 文件不完整（缺少 9999 结束标记）"));
    if (coords.isEmpty() || latestHeader.isEmpty())
        return makeCorrupt(QStringLiteral("FRD 文件为空或缺少网格/结果数据"));

    const QMap<int, QVector<double>> disp = dispSets.value(latestHeader);
    const QMap<int, QVector<double>> stress = stressSets.value(latestHeader);
    if (disp.isEmpty() || stress.isEmpty())
        return makeCorrupt(QStringLiteral("最后一个增量步缺少 DISP 或 STRESS 数据"));
    if (disp.keys() != coords.keys() || stress.keys() != coords.keys())
        return makeCorrupt(QStringLiteral("网格、位移、应力节点号不一致"));

    PostResultSet result;
    result.sourcePath = path;
    result.jobName = info.completeBaseName();
    result.nodes.reserve(coords.size());

    for (auto it = coords.constBegin(); it != coords.constEnd(); ++it) {
        const int id = it.key();
        const QVector<double> &c = it.value();
        const QVector<double> &d = disp.value(id);
        const QVector<double> &s = stress.value(id);
        if (c.size() < 3 || d.size() < 3 || s.size() < 6)
            return makeCorrupt(QStringLiteral("节点 %1 的结果分量不完整").arg(id));

        NodeResult n;
        n.nodeId = id;
        n.x = c.at(0);
        n.y = c.at(1);
        n.z = c.at(2);
        n.ux = d.at(0);
        n.uy = d.at(1);
        n.uz = d.at(2);
        n.sxx = s.at(0);
        n.syy = s.at(1);
        n.szz = s.at(2);
        n.sxy = s.at(3);
        n.syz = s.at(4);
        n.szx = s.at(5);

        const double r = std::hypot(n.x, n.y);
        n.sigmaTheta = r > 0.0
                           ? (n.sxx * n.y * n.y + n.syy * n.x * n.x - 2.0 * n.sxy * n.x * n.y) / (r * r)
                           : n.sxx;
        n.sigmaZ = n.szz;
        n.sigmaEq = std::sqrt(
            0.5 * ((n.sxx - n.syy) * (n.sxx - n.syy) + (n.syy - n.szz) * (n.syy - n.szz)
                   + (n.szz - n.sxx) * (n.szz - n.sxx))
            + 3.0 * (n.sxy * n.sxy + n.syz * n.syz + n.szx * n.szx));

        if (!std::isfinite(n.sigmaTheta) || !std::isfinite(n.sigmaZ) || !std::isfinite(n.sigmaEq)
            || !std::isfinite(n.displacement()))
            return makeCorrupt(QStringLiteral("节点 %1 的计算结果非有限值").arg(id));
        if (!principalStressesFromTensor(n.sxx, n.syy, n.szz, n.sxy, n.syz, n.szx,
                                         n.sigma1, n.sigma2, n.sigma3))
            return makeCorrupt(QStringLiteral("节点 %1 的主应力计算失败").arg(id));
        result.nodes.append(n);
    }

    if (result.nodes.isEmpty())
        return makeCorrupt(QStringLiteral("结果中没有任何节点"));
    result.hasPrincipal = true;
    accumulateMaxima(result);
    out = result;
    return PostStatus::success();
}

PostStatus readResultCsvFile(const QString &path, PostResultSet &out)
{
    out = PostResultSet();
    if (path.isEmpty())
        return makeCorrupt(QStringLiteral("结果文件路径为空"));

    const QFileInfo info(path);
    if (!info.exists())
        return makeCorrupt(QStringLiteral("文件不存在：%1").arg(info.fileName()));

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return makeCorrupt(QStringLiteral("无法打开：%1").arg(info.fileName()));
    QByteArray raw = file.readAll();
    file.close();
    if (raw.isEmpty())
        return makeCorrupt(QStringLiteral("文件为空：%1").arg(info.fileName()));
    if (raw.startsWith("\xEF\xBB\xBF"))
        raw.remove(0, 3);

    const QStringList lines = QString::fromUtf8(raw).split(QLatin1Char('\n'));
    int li = 0;
    while (li < lines.size() && lines.at(li).trimmed().isEmpty())
        ++li;
    if (li >= lines.size())
        return makeCorrupt(QStringLiteral("CSV 没有表头"));

    const QStringList header = lines.at(li).trimmed().split(QLatin1Char(','));
    QHash<QString, int> col;
    QHash<QString, int> colLower;
    for (int i = 0; i < header.size(); ++i) {
        const QString name = header.at(i).trimmed();
        col.insert(name, i);
        colLower.insert(name.toLower(), i);
    }

    const QStringList required{
        QStringLiteral("node_id"), QStringLiteral("x_mm"), QStringLiteral("y_mm"), QStringLiteral("z_mm"),
        QStringLiteral("ux_mm"), QStringLiteral("uy_mm"), QStringLiteral("uz_mm"),
        QStringLiteral("sigma_theta_MPa"), QStringLiteral("sigma_z_MPa"), QStringLiteral("sigma_eq_MPa")};
    for (const QString &name : required) {
        if (!col.contains(name))
            return makeCorrupt(QStringLiteral("CSV 缺少列 %1：%2").arg(name, info.fileName()));
    }

    // V2-P0-03 新增字段（按列名兼容读取；大小写不敏感；旧 10 列 CSV 保持可用）
    auto lowerIndex = [&colLower](std::initializer_list<const char *> names) -> int {
        for (const char *name : names) {
            const auto it = colLower.constFind(QString::fromLatin1(name).toLower());
            if (it != colLower.constEnd())
                return it.value();
        }
        return -1;
    };
    const int iS1 = lowerIndex({"sigma_1_mpa", "sigma_1", "sigma1_mpa", "sigma1"});
    const int iS2 = lowerIndex({"sigma_2_mpa", "sigma_2", "sigma2_mpa", "sigma2"});
    const int iS3 = lowerIndex({"sigma_3_mpa", "sigma_3", "sigma3_mpa", "sigma3"});
    const int principalCols = (iS1 >= 0 ? 1 : 0) + (iS2 >= 0 ? 1 : 0) + (iS3 >= 0 ? 1 : 0);
    if (principalCols != 0 && principalCols != 3)
        return makeCorrupt(QStringLiteral("CSV 主应力列不完整（需同时提供 sigma_1/2/3_MPa）：%1")
                               .arg(info.fileName()));
    const bool hasPrincipalColumns = (principalCols == 3);

    const int iRfx = lowerIndex({"rf_x_n", "rf_x", "rfx_n", "rfx"});
    const int iRfy = lowerIndex({"rf_y_n", "rf_y", "rfy_n", "rfy"});
    const int iRfz = lowerIndex({"rf_z_n", "rf_z", "rfz_n", "rfz"});
    const int reactionCols = (iRfx >= 0 ? 1 : 0) + (iRfy >= 0 ? 1 : 0) + (iRfz >= 0 ? 1 : 0);
    if (reactionCols != 0 && reactionCols != 3)
        return makeCorrupt(QStringLiteral("CSV 支座反力列不完整（需同时提供 RF_x/y/z_N）：%1")
                               .arg(info.fileName()));
    const bool hasReactionColumns = (reactionCols == 3);

    const int iThetaApp = lowerIndex({"sigma_theta_applicable", "sigma_theta_status"});
    const int tensorIdx[6] = {
        colLower.value(QStringLiteral("sxx_mpa"), -1), colLower.value(QStringLiteral("syy_mpa"), -1),
        colLower.value(QStringLiteral("szz_mpa"), -1), colLower.value(QStringLiteral("sxy_mpa"), -1),
        colLower.value(QStringLiteral("syz_mpa"), -1), colLower.value(QStringLiteral("szx_mpa"), -1)};
    bool tensorAny = false;
    bool tensorAll = true;
    for (int idx : tensorIdx) {
        tensorAny = tensorAny || idx >= 0;
        tensorAll = tensorAll && idx >= 0;
    }
    if (tensorAny && !tensorAll)
        return makeCorrupt(QStringLiteral("CSV 应力张量列不完整（需同时提供 sxx..szx_MPa）：%1")
                               .arg(info.fileName()));

    PostResultSet result;
    result.sourcePath = path;
    result.jobName = info.completeBaseName();
    if (result.jobName.startsWith(QLatin1String("result_")))
        result.jobName = result.jobName.mid(7);

    bool thetaColumnSeen = false;
    bool anyThetaApplicable = false;
    QSet<int> seen;
    for (++li; li < lines.size(); ++li) {
        const QString ln = lines.at(li).trimmed();
        if (ln.isEmpty())
            continue;
        const QStringList f = ln.split(QLatin1Char(','));
        if (f.size() < header.size())
            return makeCorrupt(QStringLiteral("CSV 第 %1 行列数不足").arg(li + 1));

        auto readAt = [&](int index, bool &ok) -> double {
            if (index < 0 || index >= f.size()) {
                ok = false;
                return 0.0;
            }
            const QString text = f.at(index).trimmed();
            bool good = false;
            const double v = text.toDouble(&good);
            if (!good || !std::isfinite(v))
                ok = false;
            return v;
        };
        auto readDouble = [&](const QString &name, bool &ok) -> double {
            return readAt(col.value(name), ok);
        };

        bool ok = true;
        NodeResult n;
        bool okId = false;
        n.nodeId = f.at(col.value(QStringLiteral("node_id"))).trimmed().toInt(&okId);
        if (!okId || n.nodeId <= 0 || seen.contains(n.nodeId))
            return makeCorrupt(QStringLiteral("CSV 第 %1 行节点号无效或重复").arg(li + 1));
        n.x = readDouble(QStringLiteral("x_mm"), ok);
        n.y = readDouble(QStringLiteral("y_mm"), ok);
        n.z = readDouble(QStringLiteral("z_mm"), ok);
        n.ux = readDouble(QStringLiteral("ux_mm"), ok);
        n.uy = readDouble(QStringLiteral("uy_mm"), ok);
        n.uz = readDouble(QStringLiteral("uz_mm"), ok);
        n.sigmaTheta = readDouble(QStringLiteral("sigma_theta_MPa"), ok);
        n.sigmaZ = readDouble(QStringLiteral("sigma_z_MPa"), ok);
        n.sigmaEq = readDouble(QStringLiteral("sigma_eq_MPa"), ok);
        if (!ok)
            return makeCorrupt(QStringLiteral("CSV 第 %1 行含无效数值").arg(li + 1));

        if (tensorAll) {
            bool okTensor = true;
            n.sxx = readAt(tensorIdx[0], okTensor);
            n.syy = readAt(tensorIdx[1], okTensor);
            n.szz = readAt(tensorIdx[2], okTensor);
            n.sxy = readAt(tensorIdx[3], okTensor);
            n.syz = readAt(tensorIdx[4], okTensor);
            n.szx = readAt(tensorIdx[5], okTensor);
            if (!okTensor)
                return makeCorrupt(QStringLiteral("CSV 第 %1 行应力张量列无效").arg(li + 1));
        }

        if (hasPrincipalColumns) {
            bool okP = true;
            n.sigma1 = readAt(iS1, okP);
            n.sigma2 = readAt(iS2, okP);
            n.sigma3 = readAt(iS3, okP);
            if (!okP)
                return makeCorrupt(QStringLiteral("CSV 第 %1 行主应力列无效").arg(li + 1));
            result.hasPrincipal = true;
        } else if (tensorAll) {
            if (!principalStressesFromTensor(n.sxx, n.syy, n.szz, n.sxy, n.syz, n.szx,
                                             n.sigma1, n.sigma2, n.sigma3))
                return makeCorrupt(QStringLiteral("CSV 第 %1 行主应力计算失败").arg(li + 1));
            result.hasPrincipal = true;
        }

        if (hasReactionColumns) {
            bool okR = true;
            n.rfx = readAt(iRfx, okR);
            n.rfy = readAt(iRfy, okR);
            n.rfz = readAt(iRfz, okR);
            if (!okR)
                return makeCorrupt(QStringLiteral("CSV 第 %1 行支座反力列无效").arg(li + 1));
            result.hasReaction = true;
        }

        if (iThetaApp >= 0) {
            // 兼容两种写法：4 号求解器 sigma_theta_status = available / not_applicable，
            // 6 号旧测试与外部脚本 sigma_theta_applicable = 1/0。
            const QString txt = f.at(iThetaApp).trimmed().toLower();
            bool applicable = true;
            if (txt == QLatin1String("0") || txt == QLatin1String("false") || txt == QLatin1String("no")
                || txt == QLatin1String("not_applicable") || txt == QLatin1String("unavailable")
                || txt == QLatin1String("na")) {
                applicable = false;
            } else if (txt == QLatin1String("1") || txt == QLatin1String("true")
                       || txt == QLatin1String("yes") || txt == QLatin1String("available")) {
                applicable = true;
            } else {
                bool okNum = false;
                const double v = txt.toDouble(&okNum);
                if (!okNum || !std::isfinite(v))
                    return makeCorrupt(QStringLiteral("CSV 第 %1 行 sigma_theta_applicable/sigma_theta_status 无效").arg(li + 1));
                applicable = (v != 0.0);
            }
            n.sigmaThetaApplicable = applicable;
            thetaColumnSeen = true;
            anyThetaApplicable = anyThetaApplicable || applicable;
        }

        seen.insert(n.nodeId);
        result.nodes.append(n);
    }

    if (thetaColumnSeen)
        result.sigmaThetaApplicable = anyThetaApplicable;

    if (result.nodes.isEmpty())
        return makeCorrupt(QStringLiteral("CSV 没有节点数据：%1").arg(info.fileName()));

    std::sort(result.nodes.begin(), result.nodes.end(),
              [](const NodeResult &a, const NodeResult &b) { return a.nodeId < b.nodeId; });
    accumulateMaxima(result);
    out = result;
    return PostStatus::success();
}

PostStatus readResultFile(const QString &path, PostResultSet &out)
{
    out = PostResultSet();
    if (path.isEmpty())
        return makeCorrupt(QStringLiteral("结果文件路径为空"));
    if (path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive))
        return readResultCsvFile(path, out);
    return readFrdFile(path, out);
}

} // namespace PV