#pragma once
#include "FITK_Kernel/FITKCore/FITKActionOperator.h"
#include "CalculiXProcess.h"

namespace ModelOper {
class OperatorCalculiXSolve : public Core::FITKActionOperator {
    Q_OBJECT
public:
    OperatorCalculiXSolve();
    bool execProfession() override;
    PV::CalculiXProcess *process() { return &m_solver; }
private:
    PV::CalculiXProcess m_solver;
};
}
