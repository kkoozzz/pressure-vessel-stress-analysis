#include "PVResultAdaptor.h"

namespace PVProj {

PVResultAdaptor::PVResultAdaptor(ResultData *data)
    : PVHDF5AdaptorBase(QStringLiteral("result"), QStringLiteral("mm-MPa")), m_data(data)
{
}

bool PVResultAdaptor::writeData(H5::Group &group, ProjectIoResult &res)
{
    Q_UNUSED(res);
    const ResultData &d = *m_data;
    writeStringAttr(group, "job_name", d.jobName, 256);
    writeStringAttr(group, "solver_name", d.solverName, 64);
    writeStringAttr(group, "solver_version", d.solverVersion, 64);
    writeStringAttr(group, "analysis_type", d.analysisType, 64);
    writeStringAttr(group, "finished_utc", d.finishedUtc, 64);
    writeStringAttr(group, "frd_sha256", d.frdSha256, 128);
    writeDoubleAttr(group, "max_sigma_eq_MPa", d.maxSigmaEq_MPa);
    writeDoubleAttr(group, "max_deflection_mm", d.maxDeflection_mm);
    writeStringAttr(group, "conclusion", d.conclusion, 512);
    writeStringAttr(group, "warnings", d.warnings.join(QLatin1Char('\n')), 4096);

    const bool hasStep = !d.displacement.isEmpty() || !d.sigmaEq.isEmpty()
                         || !d.sigmaTheta.isEmpty() || !d.sigmaZ.isEmpty();
    if (hasStep) {
        H5::Group step = group.createGroup("step0");
        const int n = qMax(d.sigmaEq.size(), d.sigmaTheta.size());
        if (!d.displacement.isEmpty())
            writeDoubleDataset2D(step, "displacement", d.displacement, d.displacement.size() / 3, 3);
        if (!d.sigmaEq.isEmpty())
            writeDoubleDataset1D(step, "sigma_eq", d.sigmaEq);
        if (!d.sigmaTheta.isEmpty())
            writeDoubleDataset1D(step, "sigma_theta", d.sigmaTheta);
        if (!d.sigmaZ.isEmpty())
            writeDoubleDataset1D(step, "sigma_z", d.sigmaZ);

        if (!d.linearizations.isEmpty()) {
            H5::Group lin = step.createGroup("linearization");
            for (const LinearizationPath &path : d.linearizations) {
                if (path.id.isEmpty())
                    continue;
                H5::Group pg = lin.createGroup(path.id.toUtf8().constData());
                if (!path.s_mm.isEmpty())
                    writeDoubleDataset1D(pg, "s_mm", path.s_mm);
                if (!path.sigma_m_MPa.isEmpty())
                    writeDoubleDataset1D(pg, "sigma_m_MPa", path.sigma_m_MPa);
                if (!path.sigma_b_MPa.isEmpty())
                    writeDoubleDataset1D(pg, "sigma_b_MPa", path.sigma_b_MPa);
            }
        }
        Q_UNUSED(n);
    }
    return true;
}

bool PVResultAdaptor::readData(const H5::Group &group, ProjectIoResult &res)
{
    ResultData &d = *m_data;
    d = ResultData();

    d.jobName = readStringAttr(group, "job_name");
    bool solverOk = false;
    const QString solver = readStringAttr(group, "solver_name", &solverOk);
    if (solverOk && !solver.isEmpty())
        d.solverName = solver;
    d.solverVersion = readStringAttr(group, "solver_version");
    d.analysisType = readStringAttr(group, "analysis_type");
    d.finishedUtc = readStringAttr(group, "finished_utc");
    d.frdSha256 = readStringAttr(group, "frd_sha256");
    readDoubleAttr(group, "max_sigma_eq_MPa", &d.maxSigmaEq_MPa);
    readDoubleAttr(group, "max_deflection_mm", &d.maxDeflection_mm);
    d.conclusion = readStringAttr(group, "conclusion");

    bool warnOk = false;
    const QString warnings = readStringAttr(group, "warnings", &warnOk);
    if (warnOk && !warnings.isEmpty())
        d.warnings = warnings.split(QLatin1Char('\n'), QString::KeepEmptyParts);

    if (!group.nameExists("step0"))
        return true; // 允许仅保存结果摘要（未算完）

    H5::Group step = group.openGroup("step0");

    int rows = 0;
    int cols = 0;
    if (step.nameExists("displacement")) {
        if (!readDoubleDataset2D(step, "displacement", &d.displacement, &rows, &cols) || cols != 3) {
            setError(res, ProjectError::Incompatible,
                     QStringLiteral("/result/step0/displacement 列数应为 3（PV-E012）"));
            return false;
        }
    }
    const QVector<QString> names = { QStringLiteral("sigma_eq"), QStringLiteral("sigma_theta"),
                                     QStringLiteral("sigma_z") };
    QVector<double> *targets[3] = { &d.sigmaEq, &d.sigmaTheta, &d.sigmaZ };
    int nodeCount = -1;
    for (int k = 0; k < 3; ++k) {
        if (!step.nameExists(names[k].toUtf8().constData()))
            continue;
        if (!readDoubleDataset1D(step, names[k].toUtf8().constData(), targets[k])) {
            setError(res, ProjectError::Incompatible,
                     QStringLiteral("/result/step0/%1 读取失败（PV-E012）").arg(names[k]));
            return false;
        }
        if (nodeCount < 0)
            nodeCount = targets[k]->size();
        else if (targets[k]->size() != nodeCount) {
            setError(res, ProjectError::Incompatible,
                     QStringLiteral("/result/step0 各应力数组长度不一致（PV-E012）"));
            return false;
        }
    }
    if (nodeCount >= 0 && !d.displacement.isEmpty() && d.displacement.size() != nodeCount * 3) {
        setError(res, ProjectError::Incompatible,
                 QStringLiteral("/result/step0 displacement 节点数与应力数组不一致（PV-E012）"));
        return false;
    }

    if (step.nameExists("linearization")) {
        H5::Group lin = step.openGroup("linearization");
        const hsize_t count = lin.getNumObjs();
        for (hsize_t i = 0; i < count; ++i) {
            const std::string name = lin.getObjnameByIdx(i);
            H5::Group pg = lin.openGroup(name);
            LinearizationPath path;
            path.id = QString::fromUtf8(name.c_str());
            if (pg.nameExists("s_mm"))
                readDoubleDataset1D(pg, "s_mm", &path.s_mm);
            if (pg.nameExists("sigma_m_MPa"))
                readDoubleDataset1D(pg, "sigma_m_MPa", &path.sigma_m_MPa);
            if (pg.nameExists("sigma_b_MPa"))
                readDoubleDataset1D(pg, "sigma_b_MPa", &path.sigma_b_MPa);
            d.linearizations.append(path);
        }
    }
    return true;
}

} // namespace PVProj
