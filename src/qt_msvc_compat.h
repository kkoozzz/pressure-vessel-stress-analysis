#pragma once
// Qt 5.14（msvc2017_64）与 VS 2026 工具集（MSVC >= 14.50 / _MSC_VER >= 1950）兼容补丁。
//
// Qt 5.14 的 qcompilerdetection.h 检测到 MSVC 就无条件定义：
//   #define QT_MAKE_CHECKED_ARRAY_ITERATOR(x, N)   stdext::make_checked_array_iterator(x, size_t(N))
//   #define QT_MAKE_UNCHECKED_ARRAY_ITERATOR(x)     stdext::make_unchecked_array_iterator(x)
// 而 VS 2026 的 STL 已移除这两个旧扩展，导致 QVector/QList/QVarLengthArray 的
// operator== 等内联成员一旦被实例化就报 C2653/C3861。
// 这里只针对新版工具集补上最小实现（直接返回原指针），旧工具集不参与，避免重定义。
#include <cstddef>

#if defined(_MSC_VER) && _MSC_VER >= 1950
namespace stdext {
template <class T>
inline T* make_checked_array_iterator(T* p, std::size_t) noexcept
{
    return p;
}

template <class T>
inline T* make_unchecked_array_iterator(T* p) noexcept
{
    return p;
}
}
#endif
