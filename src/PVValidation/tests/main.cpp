#include "PVLog.h"
#include "PVSolverGuard.h"
#include "PVValidator.h"

#include <QFile>
#include <QTextStream>
#include <QDir>

#ifdef Q_OS_WIN
#  include <windows.h>
#endif

using namespace PV;

static int g_pass = 0;
static int g_fail = 0;

static void printLine(const QString &line)
{
    QTextStream out(stdout);
    out.setCodec("UTF-8");
    out << line << "\n";
    out.flush();
}

static void check(bool condition, const QString &name)
{
    if (condition) {
        ++g_pass;
        printLine(QStringLiteral("PASS  ") + name);
    } else {
        ++g_fail;
        printLine(QStringLiteral("FAIL  ") + name);
    }
}

static bool hasCode(const CheckResult &r, ErrorCode code)
{
    for (const Issue &i : r.issues) {
        if (i.code == code)
            return true;
    }
    return false;
}

int main()
{
#ifdef Q_OS_WIN
    SetConsoleOutputCP(65001);
#endif

    const Validator validator;

    // ---------- IH-06 非法字符 / 空值（T-010） ----------
    CheckResult invalid = validator.validateNumber(QStringLiteral("壁厚"), QStringLiteral("abc"),
                                                  QStringLiteral("mm"), 1.0, 50.0);
    check(invalid.hasBlocker() && hasCode(invalid, ErrorCode::E002_InvalidChar),
          QStringLiteral("T-010 'abc' 拦截并报 PV-E002"));

    invalid = validator.validateNumber(QStringLiteral("壁厚"), QStringLiteral("   "),
                                       QStringLiteral("mm"), 1.0, 50.0);
    check(invalid.hasBlocker() && hasCode(invalid, ErrorCode::E002_InvalidChar),
          QStringLiteral("T-010 空值拦截并报 PV-E002"));

    invalid = validator.validateNumber(QStringLiteral("壁厚"), QStringLiteral("1e"),
                                       QStringLiteral("mm"), 1.0, 50.0);
    check(invalid.hasBlocker() && hasCode(invalid, ErrorCode::E002_InvalidChar),
          QStringLiteral("T-010 '1e' 拦截并报 PV-E002"));

    CheckResult okNumber = validator.validateNumber(QStringLiteral("壁厚"), QStringLiteral("10"),
                                                    QStringLiteral("mm"), 1.0, 50.0);
    check(okNumber.ok() && okNumber.issues.isEmpty(),
          QStringLiteral("合法输入 10 mm 通过校验"));

    // ---------- IH-01~IH-03 范围（T-008 / T-009） ----------
    CheckResult low = validator.validateNumber(QStringLiteral("壁厚"), QStringLiteral("0.8"),
                                               QStringLiteral("mm"), Rules::TMin, Rules::TMax);
    check(low.hasBlocker() && hasCode(low, ErrorCode::E001_OutOfRange),
          QStringLiteral("T-008 壁厚 0.8 mm 越界拦截（PV-E001）"));
    check(low.summary().contains(QStringLiteral("1~50")),
          QStringLiteral("T-008 提示文案含允许范围 1~50"));

    CheckResult dSmall = validator.validateGeometry(50.0, 10.0);
    check(dSmall.hasBlocker() && dSmall.blockedFields().contains(QStringLiteral("外径")),
          QStringLiteral("外径 50 mm 越界拦截"));

    CheckResult dOk = validator.validateGeometry(508.0, 10.0);
    check(dOk.ok() && dOk.issues.isEmpty(),
          QStringLiteral("DN500 基准算例（D=508, t=10）无告警"));

    CheckResult thinWarn = validator.validateGeometry(508.0, 30.0);
    check(thinWarn.ok() && thinWarn.hasWarning(),
          QStringLiteral("厚壁 30 mm 仅告警不阻断（薄壁假设）"));

    CheckResult pZero = validator.validatePressure(0.0);
    check(pZero.hasBlocker() && pZero.summary().contains(QStringLiteral("大于 0")),
          QStringLiteral("T-009 内压 0 阻断并提示须大于 0"));

    CheckResult pOver = validator.validatePressure(45.0);
    check(pOver.hasBlocker() && hasCode(pOver, ErrorCode::E001_OutOfRange),
          QStringLiteral("T-009 内压 45 MPa 超上限拦截"));

    // ---------- IH-04 材料 ----------
    CheckResult matBad = validator.validateMaterial(0.0, 0.3);
    check(matBad.hasBlocker() && matBad.blockedFields().contains(QStringLiteral("弹性模量")),
          QStringLiteral("弹性模量 0 拦截"));

    CheckResult nuBad = validator.validateMaterial(2.1e5, 0.5);
    check(nuBad.hasBlocker() && nuBad.blockedFields().contains(QStringLiteral("泊松比")),
          QStringLiteral("泊松比 0.5 拦截（物理上限）"));

    CheckResult matOk = validator.validateMaterial(2.1e5, 0.3);
    check(matOk.ok() && matOk.issues.isEmpty(), QStringLiteral("Q345R 材料参数通过校验"));

    // ---------- IH-06 网格 ----------
    CheckResult meshBad = validator.validateMesh(6.0, 10.0, 2);
    check(meshBad.hasBlocker() && meshBad.blockedFields().contains(QStringLiteral("网格尺寸")),
          QStringLiteral("网格尺寸 6 mm > t/2 拦截"));

    CheckResult layerBad = validator.validateMesh(4.0, 10.0, 1);
    check(layerBad.hasBlocker() && layerBad.blockedFields().contains(QStringLiteral("径向层数")),
          QStringLiteral("径向 1 层拦截（需 ≥ 2 层）"));

    CheckResult meshOk = validator.validateMesh(5.0, 10.0, 3);
    check(meshOk.ok() && meshOk.issues.isEmpty(), QStringLiteral("网格 5 mm / 3 层通过校验"));

    // ---------- IH-05 弯头（PV-E008） ----------
    CheckResult elbowBad = validator.validateElbow(0.8 * 508.0, 508.0);
    check(elbowBad.hasBlocker() && hasCode(elbowBad, ErrorCode::E008_ElbowRadius),
          QStringLiteral("弯头 0.8D 拦截（PV-E008）"));

    CheckResult elbowWarn = validator.validateElbow(1.2 * 508.0, 508.0);
    check(elbowWarn.ok() && elbowWarn.hasWarning(),
          QStringLiteral("弯头 1.2D 告警不阻断（短半径）"));

    CheckResult elbowOk = validator.validateElbow(1.5 * 508.0, 508.0);
    check(elbowOk.ok() && elbowOk.issues.isEmpty(), QStringLiteral("弯头 1.5D 长半径通过"));

    // ---------- T-011b 全角数字归一化（B-004） ----------
    check(normalizeNumberText(QStringLiteral("１０．５")) == QStringLiteral("10.5"),
          QStringLiteral("T-011b 全角数字与小数点归一化为 10.5"));
    check(normalizeNumberText(QStringLiteral("－１　＋２")) == QStringLiteral("-1 +2"),
          QStringLiteral("T-011b 全角符号与空格归一化"));
    CheckResult fwOk = validator.validateNumber(QStringLiteral("壁厚"), QStringLiteral("１０"),
                                                QStringLiteral("mm"), 1.0, 50.0);
    check(fwOk.ok() && fwOk.issues.isEmpty(),
          QStringLiteral("T-011b 全角 '１０' 归一化后通过校验"));
    CheckResult fwLow = validator.validateNumber(QStringLiteral("壁厚"), QStringLiteral("０．８"),
                                                 QStringLiteral("mm"), 1.0, 50.0);
    check(fwLow.hasBlocker() && hasCode(fwLow, ErrorCode::E001_OutOfRange)
              && !hasCode(fwLow, ErrorCode::E002_InvalidChar),
          QStringLiteral("T-011b 全角 '０．８' 归一化后按范围拦截（E001，非 E002）"));

    // ---------- V2-P1-02 流体输入（温度/粗糙度/高差） ----------
    CheckResult fluidOk = validator.validateFluid(20.0, 0.045, 0.0, 3000.0, 101.325, 10.0, 60.0);
    check(fluidOk.ok() && fluidOk.issues.isEmpty(),
          QStringLiteral("流体输入 T=20 ℃ / ε=0.045 / Δz=0 通过校验"));
    CheckResult tempHigh = validator.validateFluid(80.0, 0.045, 0.0, 3000.0, 101.325, 10.0, 60.0);
    check(tempHigh.hasBlocker() && tempHigh.blockedFields().contains(QStringLiteral("介质温度")),
          QStringLiteral("水温 80 ℃ 超出物性表 10~60 ℃ 拦截"));
    CheckResult tempLow = validator.validateFluid(5.0, 0.045, 0.0, 3000.0, 101.325, 10.0, 60.0);
    check(tempLow.hasBlocker() && tempLow.blockedFields().contains(QStringLiteral("介质温度")),
          QStringLiteral("水温 5 ℃ 低于物性表 10 ℃ 拦截"));
    CheckResult roughBad = validator.validateFluid(20.0, -0.1, 0.0, 3000.0, 101.325, 10.0, 60.0);
    check(roughBad.hasBlocker() && roughBad.blockedFields().contains(QStringLiteral("管壁绝对粗糙度")),
          QStringLiteral("粗糙度 -0.1 mm 拦截"));
    CheckResult roughZero = validator.validateFluid(20.0, 0.0, 0.0, 3000.0, 101.325, 10.0, 60.0);
    check(roughZero.ok() && roughZero.issues.isEmpty(),
          QStringLiteral("粗糙度 0（光滑管）通过校验"));
    CheckResult dzBad = validator.validateFluid(20.0, 0.045, 1500.0, 3000.0, 101.325, 10.0, 60.0);
    check(dzBad.hasBlocker() && dzBad.blockedFields().contains(QStringLiteral("标高差")),
          QStringLiteral("高差 1500 m 超出 ±1000 m 拦截"));
    CheckResult dzNeg = validator.validateFluid(20.0, 0.045, -500.0, 3000.0, 101.325, 10.0, 60.0);
    check(dzNeg.ok() && dzNeg.issues.isEmpty(), QStringLiteral("高差 -500 m 通过校验"));
    CheckResult qBad = validator.validateFluid(20.0, 0.045, 0.0, 0.0, 101.325, 10.0, 60.0);
    check(qBad.hasBlocker() && qBad.blockedFields().contains(QStringLiteral("体积流量")),
          QStringLiteral("体积流量 0 拦截"));
    CheckResult peBad = validator.validateFluid(20.0, 0.045, 0.0, 3000.0, -1.0, 10.0, 60.0);
    check(peBad.hasBlocker() && peBad.blockedFields().contains(QStringLiteral("外部环境压力")),
          QStringLiteral("外部环境压力 -1 kPa 拦截"));
    CheckResult peHigh = validator.validateFluid(20.0, 0.045, 0.0, 3000.0, 10001.0, 10.0, 60.0);
    check(peHigh.hasBlocker() && peHigh.blockedFields().contains(QStringLiteral("外部环境压力")),
          QStringLiteral("外部环境压力 10001 kPa 超上限拦截"));

    // ---------- V2-P1-01 多弯头 / 支管参数 ----------
    CheckResult bendOk = validator.validateBend(90.0, 1.5 * 508.0, 508.0, 2, 500.0, 5000.0);
    check(bendOk.ok() && bendOk.issues.isEmpty(),
          QStringLiteral("双弯头 90° / 1.5D / 间距 500 mm 通过"));
    CheckResult bend45 = validator.validateBend(45.0, 1.5 * 508.0, 508.0, 1, 0.0, 5000.0);
    check(bend45.ok() && bend45.issues.isEmpty(), QStringLiteral("45° 单弯头通过校验"));
    CheckResult bendAng = validator.validateBend(60.0, 1.5 * 508.0, 508.0, 1, 0.0, 5000.0);
    check(bendAng.hasBlocker() && hasCode(bendAng, ErrorCode::E008_ElbowRadius)
              && bendAng.blockedFields().contains(QStringLiteral("弯头角度")),
          QStringLiteral("弯头角度 60° 拦截（PV-E008）"));
    CheckResult bendCnt = validator.validateBend(90.0, 1.5 * 508.0, 508.0, 4, 500.0, 5000.0);
    check(bendCnt.hasBlocker() && bendCnt.blockedFields().contains(QStringLiteral("弯头数量")),
          QStringLiteral("弯头数量 4 个超出 1~3 拦截"));
    CheckResult bendSp = validator.validateBend(90.0, 1.5 * 508.0, 508.0, 2, 0.0, 5000.0);
    check(bendSp.hasBlocker() && bendSp.blockedFields().contains(QStringLiteral("弯头间直管长度")),
          QStringLiteral("多弯头间距 0 mm 拦截"));
    CheckResult branchOk = validator.validateBranch(219.0, 6.0, 300.0, 1000.0, 508.0, 5000.0);
    check(branchOk.ok() && branchOk.issues.isEmpty(), QStringLiteral("支管参数（Db=219、tb=6、zb=1000）通过"));
    CheckResult brDb = validator.validateBranch(600.0, 6.0, 300.0, 1000.0, 508.0, 5000.0);
    check(brDb.hasBlocker() && brDb.blockedFields().contains(QStringLiteral("支管外径")),
          QStringLiteral("支管外径大于主管外径拦截"));
    CheckResult brTb = validator.validateBranch(219.0, 110.0, 300.0, 1000.0, 508.0, 5000.0);
    check(brTb.hasBlocker() && brTb.blockedFields().contains(QStringLiteral("支管壁厚")),
          QStringLiteral("支管壁厚 ≥ 支管外径一半拦截"));
    CheckResult brZ = validator.validateBranch(219.0, 6.0, 300.0, 50.0, 508.0, 5000.0);
    check(brZ.hasBlocker() && brZ.blockedFields().contains(QStringLiteral("支管位置")),
          QStringLiteral("支管位置距端面不足 Db/2 拦截"));
    CheckResult brL = validator.validateBranch(219.0, 6.0, 0.0, 1000.0, 508.0, 5000.0);
    check(brL.hasBlocker() && brL.blockedFields().contains(QStringLiteral("支管长度")),
          QStringLiteral("支管长度 0 拦截"));

    // ---------- PV-E009 / PV-E010 告警 ----------
    CheckResult cav = Validator::warnings(0.012, 0.0023, false, 0.101325);
    check(cav.ok() && cav.hasWarning() && hasCode(cav, ErrorCode::E009_CavitationRisk),
          QStringLiteral("最小绝压 0.012 MPa 低于阈值报 PV-E009 告警不阻断"));
    CheckResult ext = Validator::warnings(0.5, 0.0023, true, 0.101325);
    check(ext.ok() && ext.hasWarning() && hasCode(ext, ErrorCode::E010_ExternalPressure),
          QStringLiteral("存在负净压段报 PV-E010 告警不阻断"));
    CheckResult warnOk = Validator::warnings(0.5, 0.0023, false, 101.325);
    check(warnOk.ok() && warnOk.issues.isEmpty(),
          QStringLiteral("最小绝压充足且无外压段时不告警"));

    // ---------- IH-07/08 前置条件（T-011） ----------
    CheckResult pre = Validator::precheck(false, false, false, false);
    check(pre.issues.size() == 4 && pre.hasBlocker(),
          QStringLiteral("T-011 四项缺失全部报出（4 条）"));
    check(pre.summary().contains(QStringLiteral("定义材料")),
          QStringLiteral("T-011 提示定位到材料定义"));

    CheckResult preOk = Validator::precheck(true, true, true, true);
    check(preOk.ok() && preOk.issues.isEmpty(), QStringLiteral("前置条件齐备时放行求解"));

    // ---------- IH-09~IH-12 求解失败（T-012） ----------
    SolverGuard guard;
    int rollbacks = 0;
    guard.setRollback([&rollbacks]() { ++rollbacks; });

    CheckResult solverMissing = guard.beforeLaunch(QStringLiteral("D:/not/exist/starter_win64.exe"));
    check(solverMissing.hasBlocker() && hasCode(solverMissing, ErrorCode::E004_SolverUnavailable),
          QStringLiteral("T-012 求解器路径不存在拦截（PV-E004）"));

    CheckResult starterFail = guard.afterStarter(1, QStringLiteral("ERROR: invalid element 1024"));
    check(starterFail.hasBlocker() && hasCode(starterFail, ErrorCode::E005_PreprocessFail)
              && starterFail.summary().contains(QStringLiteral("invalid element")),
          QStringLiteral("T-012 前处理失败保留日志末尾（PV-E005）"));

    CheckResult engineOk = guard.afterEngine(0, false);
    check(engineOk.ok() && rollbacks == 0, QStringLiteral("T-012 正常求解不触发回滚"));

    CheckResult engineFail = guard.afterEngine(2, false);
    check(engineFail.hasBlocker() && hasCode(engineFail, ErrorCode::E006_SolveFail)
              && rollbacks == 1,
          QStringLiteral("T-012 求解失败回滚一次（PV-E006）"));

    CheckResult engineTimeout = guard.afterEngine(0, true);
    check(engineTimeout.hasBlocker() && rollbacks == 2,
          QStringLiteral("T-012 求解超时同样回滚（PV-E006）"));

    CheckResult resultMissing = guard.validateResult(false, false);
    check(resultMissing.hasBlocker() && hasCode(resultMissing, ErrorCode::E007_ResultBroken),
          QStringLiteral("T-012 结果文件缺失拦截（PV-E007）"));

    CheckResult resultCorrupt = guard.validateResult(true, false);
    check(resultCorrupt.hasBlocker() && hasCode(resultCorrupt, ErrorCode::E007_ResultBroken),
          QStringLiteral("T-012 结果文件损坏拦截（PV-E007）"));

    CheckResult resultOk = guard.validateResult(true, true);
    check(resultOk.ok(), QStringLiteral("结果文件正常时放行"));

    // ---------- 日志可追溯 ----------
    Logger logger(QStringLiteral("logs_test"));
    const bool logged = logger.write(QStringLiteral("validate_thickness"), low,
                                     { { QStringLiteral("t"), QStringLiteral("0.8") },
                                       { QStringLiteral("unit"), QStringLiteral("mm") } });
    QFile logFile(logger.filePath());
    const bool opened = logFile.open(QIODevice::ReadOnly | QIODevice::Text);
    const QString content = opened ? QString::fromUtf8(logFile.readAll()) : QString();
    check(logged && opened && content.contains(QStringLiteral("PV-E001"))
              && content.contains(QStringLiteral("t=0.8")),
          QStringLiteral("错误日志写入并含错误码与输入快照"));

    printLine(QString());
    printLine(QStringLiteral("---- 结果汇总 ----"));
    printLine(QStringLiteral("通过: %1  失败: %2  通过率: %3%")
             .arg(g_pass)
             .arg(g_fail)
             .arg(QString::number(100.0 * g_pass / (g_pass + g_fail), 'f', 1)));

    return g_fail == 0 ? 0 : 1;
}
