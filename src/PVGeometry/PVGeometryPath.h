// UTF-8 路径辅助：PVGeometry 的 C++ 导出（OCC STEP、.inp、.bdf）在 Windows 中文/非 ASCII 目录下
// 不能把 UTF-8 字节直接交给窄字符流接口；统一经 std::filesystem::u8path 转成宽路径，
// OCC STEP 写出则先落到 ASCII 临时目录再复制到目标。
#pragma once

#include <IFSelect_ReturnStatus.hxx>
#include <STEPControl_Writer.hxx>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace pvpath {

inline bool isAscii(const std::string &s)
{
    for (unsigned char c : s)
        if (c > 127)
            return false;
    return true;
}

inline std::filesystem::path fromUtf8(const std::string &p)
{
#if defined(_WIN32)
    return std::filesystem::u8path(p);
#else
    return std::filesystem::path(p);
#endif
}

inline std::ofstream openOut(const std::string &path)
{
    return std::ofstream(fromUtf8(path));
}

inline void removeFile(const std::string &path);

inline std::ifstream openIn(const std::string &path)
{
    return std::ifstream(fromUtf8(path));
}

// 返回一个存在且可写的纯 ASCII 目录（UTF-8 形式）；找不到时返回空串。
inline std::string asciiTempDir()
{
    std::vector<std::string> bases;
    for (const char *key : {"ProgramData", "PUBLIC"}) {
        const char *v = std::getenv(key);
        if (v && isAscii(v))
            bases.push_back(v);
    }
    std::error_code ec;
    const std::string sysTemp = std::filesystem::temp_directory_path(ec).string();
    if (!ec && isAscii(sysTemp))
        bases.push_back(sysTemp);

    for (const std::string &base : bases) {
        const std::string dir = (base.size() && (base.back() == '\\' || base.back() == '/'))
            ? base + "PVStress\\tmp" : base + "\\PVStress\\tmp";
        if (!isAscii(dir))
            continue;
        std::error_code mkEc;
        std::filesystem::create_directories(fromUtf8(dir), mkEc);
        const std::string probe = dir + "\\.pv_write_probe";
        {
            std::ofstream f = openOut(probe);
            if (!f)
                continue;
        }
        removeFile(probe);
        return dir;
    }
    return std::string();
}

// OCC STEPControl_Writer::Write 只接受窄字符路径；非 ASCII 目标先写到 ASCII 临时文件再复制过去。
inline bool writeStepFile(STEPControl_Writer &writer, const std::string &stepPath, std::string &err)
{
    if (isAscii(stepPath)) {
        if (writer.Write(stepPath.c_str()) != IFSelect_RetDone) {
            err = "OCC STEP 写出失败: " + stepPath;
            return false;
        }
        return true;
    }
    const std::string tmpDir = asciiTempDir();
    if (tmpDir.empty()) {
        err = "OCC STEP 写出失败（无可用 ASCII 临时目录）: " + stepPath;
        return false;
    }
    static std::atomic<unsigned> seq{0};
    const auto tick = static_cast<unsigned long long>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const std::string tmpPath = tmpDir + "\\pv_step_" + std::to_string(tick) + "_"
                                + std::to_string(seq.fetch_add(1)) + ".step";
    if (writer.Write(tmpPath.c_str()) != IFSelect_RetDone) {
        err = "OCC STEP 写出失败: " + stepPath;
        return false;
    }
    std::error_code ec;
    std::filesystem::copy_file(fromUtf8(tmpPath), fromUtf8(stepPath),
                               std::filesystem::copy_options::overwrite_existing, ec);
    std::error_code rmEc;
    std::filesystem::remove(fromUtf8(tmpPath), rmEc);
    if (ec) {
        err = "OCC STEP 写出失败（复制到目标路径失败）: " + stepPath;
        return false;
    }
    return true;
}

inline bool ensureDir(const std::string &dir)
{
    std::error_code ec;
    std::filesystem::create_directories(fromUtf8(dir), ec);
    return !ec;
}

inline void removeFile(const std::string &path)
{
    std::error_code ec;
    std::filesystem::remove(fromUtf8(path), ec);
}

}  // namespace pvpath
