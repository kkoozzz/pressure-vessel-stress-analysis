// PVGeometryFITKMeshTests: PV::MeshData -> FastCAE FITKUnstructuredMesh 转换验证
#include "FITK/PVGeometryFITKMesh.h"
#include "PVModelBuilder.h"

#include "FITK_Interface/FITKInterfaceModel/FITKUnstructuredMesh.h"
#include "FITK_Interface/FITKInterfaceModel/FITKAbstractElement.h"
#include "FITK_Interface/FITKInterfaceModel/FITKModelEnum.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>

using namespace PV;

static int gPass = 0, gFail = 0;
static void CHECK(bool ok, const std::string &name)
{
    if (ok) { ++gPass; std::printf("PASS  %s\n", name.c_str()); }
    else { ++gFail; std::printf("FAIL  %s\n", name.c_str()); }
}

int main()
{
    // 1) 直管 C3D8 -> FITK Hex8
    {
        PVModelBuilder b;
        b.build(1000.0, 10.0, 3000.0);
        MeshParams mp;
        mp.circumDiv = 48; mp.radialLayers = 3; mp.axialDiv = 10;
        MeshData md;
        BuildResult r = b.mesh(mp, md);
        CHECK(r.ok && md.nodeCount() == 2112 && md.elementCount() == 1440, "source straight C3D8 mesh 2112 nodes / 1440 elems");
        QString err;
        Interface::FITKUnstructuredMesh *fm = PVFITK::PVGeometryFITKMesh::toFITKMesh(md, QStringLiteral("PVPipeStraight"), err);
        CHECK(fm != nullptr, "toFITKMesh(C3D8 straight) ok :: " + err.toStdString());
        if (fm)
        {
            CHECK(fm->getDataObjectName() == QStringLiteral("PVPipeStraight"), "FITK mesh name preserved");
            CHECK(fm->getNodeCount() == 2112 && fm->getElementCount() == 1440, "FITK mesh counts match 2112 / 1440");
            CHECK(fm->getNodeByID(1) != nullptr && fm->getNodeByID(2112) != nullptr, "FITK node IDs preserved (1..2112)");
            Interface::FITKAbstractElement *e0 = fm->getElementAt(0);
            CHECK(e0 && e0->getEleType() == Interface::FITKModelEnum::FITKEleType::Hex8 && e0->getNodeCount() == 8,
                  "FITK element[0] is Hex8 with 8 nodes");
            if (e0)
            {
                bool same = e0->getEleID() == 1;
                for (int k = 0; k < 8; ++k)
                    if (e0->getNodeID(k) != md.elements[k]) same = false;
                CHECK(same, "FITK element[0] id/nodes equal PV C3D8 connectivity");
            }
            CHECK(fm->getMeshDim() == Interface::FITKModelEnum::FITKMeshDim::FMDimD3, "FITK mesh dim = 3D");
            delete fm;
        }
    }

    // 2) gmsh 弯头 C3D10 -> FITK Tet10
    {
        PVModelBuilder bb;
        BuildResult rb = bb.buildBentPipe(100.0, 5.0, 150.0, 90.0, 150.0, 150.0);
        const QString gmshEnv = qEnvironmentVariable("PV_GMSH_EXE");
        const QString gmshPath = gmshEnv.isEmpty()
            ? QStringLiteral("E:/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe") : gmshEnv;
        const std::string gmsh = gmshPath.toStdString();
        if (rb.ok && std::ifstream(gmsh).good())
        {
            MeshParams mp; mp.h = 40.0; mp.secondOrder = true;
            MeshData md;
            BuildResult rg = bb.meshByGmsh(mp, md, "fitk_mesh_work", gmsh);
            CHECK(rg.ok && md.elementType == "C3D10", "source gmsh bent C3D10 mesh ok");
            if (rg.ok)
            {
                QString err;
                Interface::FITKUnstructuredMesh *fm = PVFITK::PVGeometryFITKMesh::toFITKMesh(md, QStringLiteral("PVPipeBent"), err);
                CHECK(fm != nullptr, "toFITKMesh(gmsh C3D10) ok :: " + err.toStdString());
                if (fm)
                {
                    CHECK(fm->getNodeCount() == md.nodeCount() && fm->getElementCount() == md.elementCount(),
                          "FITK C3D10 mesh counts match gmsh mesh");
                    Interface::FITKAbstractElement *e0 = fm->getElementAt(0);
                    CHECK(e0 && e0->getEleType() == Interface::FITKModelEnum::FITKEleType::Tet10 && e0->getNodeCount() == 10,
                          "FITK element[0] is Tet10 with 10 nodes");
                    delete fm;
                }
            }
        }
        else
        {
            std::printf("SKIP  gmsh not available for C3D10 conversion test\n");
        }
    }

    // 3) C3D4 -> FITK Tet4（合成单单元）
    {
        MeshData md;
        md.elementType = "C3D4"; md.nodesPerElement = 4;
        md.nodeIds = {1, 2, 3, 4};
        md.nodes = {0, 0, 0, 10, 0, 0, 0, 10, 0, 0, 0, 10};
        md.elementIds = {1};
        md.elements = {1, 2, 3, 4};
        QString err;
        Interface::FITKUnstructuredMesh *fm = PVFITK::PVGeometryFITKMesh::toFITKMesh(md, QStringLiteral("PVTet4"), err);
        CHECK(fm != nullptr && fm->getElementCount() == 1, "toFITKMesh(C3D4 synthetic) ok :: " + err.toStdString());
        if (fm)
        {
            Interface::FITKAbstractElement *e0 = fm->getElementAt(0);
            CHECK(e0 && e0->getEleType() == Interface::FITKModelEnum::FITKEleType::Tet4 && e0->getNodeCount() == 4,
                  "FITK element[0] is Tet4 with 4 nodes");
            delete fm;
        }
    }

    std::printf("\n---- summary ----\nPASS: %d   FAIL: %d   total: %d\n", gPass, gFail, gPass + gFail);
    return gFail == 0 ? 0 : 1;
}
