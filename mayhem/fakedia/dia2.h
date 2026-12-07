// mayhem/fakedia/dia2.h -- Linux stand-in for Microsoft's DIA SDK (dia2.h + msdia140.dll).
//
// PDBRipper's own code (qwinpdb.cpp) reads PDB files only through the DIA COM API, which is a
// closed-source Windows DLL (files/msdia140.dll) and cannot be built, instrumented or run on Linux.
// This header replaces it with an in-process fake: IDiaDataSource::loadDataFromPdb() reads the
// file it is given and decodes it as a serialized DIA symbol tree (format below), and every
// IDiaSymbol getter qwinpdb.cpp calls answers from that tree. Everything above the DIA boundary
// (QWinPDB::loadFromFile, getStats, handleExport, _getElem, fixOffsets, _fixBitFields, ...) is
// upstream's code, compiled unmodified.
//
// Compile with -fshort-wchar so wchar_t/BSTR/L"..." are 16-bit as on Windows (qwinpdb.cpp sizes
// its wide-string buffers for that).
//
// Input format (all integers little-endian):
//   symbol 0 is the global scope; ops apply to the "current" symbol (initially 0):
//     0xFF            start a new symbol (at most FD_MAX_SYMS); it becomes current
//     0xFE  u8 idx    make symbol idx a child of the current symbol (idx must be > current and
//                     not yet anyone's child: children form a tree, as lexical scopes do; idx may
//                     name a symbol defined later, and is ignored if it never is)
//     p (< P_COUNT)   set property p of the current symbol; the value encoding depends on its kind:
//                     BOOL/U8 1 byte, U16 2, U32/I32 4, U64/I64 8, STR u8 len + len bytes,
//                     REF u8 idx (must be > current: type references form a DAG, never a cycle),
//                     VARIANT u8 vt-selector + 4 bytes, GUID 16 bytes
//   Unknown op bytes are skipped. symIndexId is the symbol's position + 1 (it is the DIA id that
//   IDiaSession::symbolById resolves); <x>Id getters report the id of the referenced symbol x.
#ifndef FAKEDIA_DIA2_H
#define FAKEDIA_DIA2_H

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

static_assert(sizeof(wchar_t) == 2, "build with -fshort-wchar (Windows wchar_t/BSTR)");

typedef int32_t HRESULT;
typedef uint32_t DWORD;
typedef int BOOL;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef int64_t LONGLONG;
typedef uint16_t WORD;
typedef uint8_t BYTE;
typedef wchar_t WCHAR;
typedef WCHAR *BSTR;
typedef const WCHAR *LPCOLESTR;
typedef uint16_t VARTYPE;
typedef int8_t CHAR;
typedef int16_t SHORT;
typedef uint16_t USHORT;
typedef int32_t INT;
typedef uint32_t UINT;

struct GUID {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t Data4[8];
};
typedef GUID IID;
typedef GUID CLSID;

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#define S_OK ((HRESULT)0)
#define S_FALSE ((HRESULT)1)
#define E_FAIL ((HRESULT)0x80004005)
#define E_NOTIMPL ((HRESULT)0x80004001)
#define E_INVALIDARG ((HRESULT)0x80070057)
#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)
#define FAILED(hr) (((HRESULT)(hr)) < 0)
#define _uuidof(x) (GUID{})
#define __uuidof(x) (GUID{})

#define IMAGE_FILE_MACHINE_I386 0x014c
#define IMAGE_FILE_MACHINE_IA64 0x0200
#define IMAGE_FILE_MACHINE_AMD64 0x8664
#define IMAGE_FILE_MACHINE_ARM 0x01c0
#define IMAGE_FILE_MACHINE_ARM64 0xAA64

enum VARENUM { VT_EMPTY = 0, VT_I2 = 2, VT_I4 = 3, VT_I1 = 16, VT_UI1 = 17, VT_UI2 = 18, VT_UI4 = 19, VT_INT = 22, VT_UINT = 23 };

struct VARIANT {
    VARTYPE vt;
    union {
        BYTE bVal;
        USHORT uiVal;
        ULONG ulVal;
        UINT uintVal;
        INT intVal;
        CHAR cVal;
        SHORT iVal;
        LONG lVal;
        LONGLONG llVal;
    };
};

#include "cvConst.h"

enum NameSearchOptions {
    nsNone = 0,
    nsfCaseSensitive = 0x1,
    nsfCaseInsensitive = 0x2,
    nsfFNameExt = 0x4,
    nsfRegularExpression = 0x8,
    nsfUndecoratedName = 0x10,
    nsCaseSensitive = nsfCaseSensitive,
    nsCaseInsensitive = nsfCaseInsensitive,
};

inline BSTR fd_SysAllocString(const std::u16string &s)
{
    WCHAR *p = new WCHAR[s.size() + 1];
    for (size_t i = 0; i < s.size(); i++) p[i] = (WCHAR)s[i];
    p[s.size()] = 0;
    return p;
}
inline void SysFreeString(BSTR s)
{
    delete[] s;
}

enum FdKind { K_BOOL, K_U8, K_U16, K_U32, K_I32, K_U64, K_I64, K_STR, K_REF, K_VARIANT, K_GUID };

#define FAKEDIA_PROPS
#include "dia2_methods.inc"
#undef FAKEDIA_PROPS

#define FD_MAX_SYMS 64

class IDiaSymbol;
class IDiaLineNumber;
class IDiaEnumSymbols;

struct FdValue {
    bool set = false;
    uint64_t num = 0;
    std::u16string str;
    VARIANT var = {};
    GUID guid = {};
};

struct FdState {
    std::vector<std::unique_ptr<IDiaSymbol>> syms;
    std::vector<std::unique_ptr<IDiaEnumSymbols>> enums;
};
inline FdState g_fd;

class IDiaSymbol {
public:
    DWORD index = 0;
    FdValue props[P_COUNT];
    std::vector<DWORD> children;

    ULONG AddRef() { return 1; }
    ULONG Release() { return 1; }  // owned by g_fd, freed per input

    template <class T>
    HRESULT fd_get(int p, T *out)
    {
        if (!out) return E_INVALIDARG;
        if (!props[p].set) return S_FALSE;
        if (p == P_symTag) {
            *out = (T)(props[p].num % SymTagMax);
        } else {
            *out = (T)props[p].num;
        }
        return S_OK;
    }
    HRESULT fd_get(int p, BSTR *out)
    {
        if (!out) return E_INVALIDARG;
        if (!props[p].set) return S_FALSE;
        *out = fd_SysAllocString(props[p].str);
        return S_OK;
    }
    HRESULT fd_get(int p, VARIANT *out)
    {
        if (!out) return E_INVALIDARG;
        if (!props[p].set) return S_FALSE;
        *out = props[p].var;
        return S_OK;
    }
    HRESULT fd_get(int p, GUID *out)
    {
        if (!out) return E_INVALIDARG;
        if (!props[p].set) return S_FALSE;
        *out = props[p].guid;
        return S_OK;
    }
    HRESULT fd_get(int p, IDiaSymbol **out)
    {
        if (!out) return E_INVALIDARG;
        if (!props[p].set || props[p].num >= g_fd.syms.size()) return S_FALSE;
        *out = g_fd.syms[props[p].num].get();
        return S_OK;
    }
    HRESULT fd_refId(int p, DWORD *out)
    {
        if (!out) return E_INVALIDARG;
        if (!props[p].set || props[p].num >= g_fd.syms.size()) return S_FALSE;
        *out = (DWORD)props[p].num + 1;
        return S_OK;
    }

    HRESULT get_symIndexId(DWORD *pRetVal)
    {
        if (!pRetVal) return E_INVALIDARG;
        *pRetVal = index + 1;
        return S_OK;
    }
    HRESULT get_undecoratedNameEx(DWORD, BSTR *name) { return fd_get(P_undecoratedName, name); }
    HRESULT findChildren(enum SymTagEnum symtag, LPCOLESTR name, DWORD compareFlags, IDiaEnumSymbols **ppResult);

#define FAKEDIA_METHODS
#include "dia2_methods.inc"
#undef FAKEDIA_METHODS
};

class IDiaEnumSymbols {
public:
    std::vector<IDiaSymbol *> items;
    size_t pos = 0;

    ULONG AddRef() { return 1; }
    ULONG Release() { return 1; }  // owned by g_fd, freed per input
    HRESULT get_Count(LONG *pRetVal)
    {
        if (!pRetVal) return E_INVALIDARG;
        *pRetVal = (LONG)items.size();
        return S_OK;
    }
    HRESULT Item(DWORD index, IDiaSymbol **symbol)
    {
        if (!symbol) return E_INVALIDARG;
        if (index >= items.size()) return E_INVALIDARG;
        *symbol = items[index];
        return S_OK;
    }
    HRESULT Next(ULONG celt, IDiaSymbol **rgelt, ULONG *pceltFetched)
    {
        ULONG n = 0;
        while (n < celt && pos < items.size()) rgelt[n++] = items[pos++];
        if (pceltFetched) *pceltFetched = n;
        return n == celt ? S_OK : S_FALSE;
    }
    HRESULT Skip(ULONG celt)
    {
        pos += celt;
        if (pos > items.size()) {
            pos = items.size();
            return S_FALSE;
        }
        return S_OK;
    }
    HRESULT Reset()
    {
        pos = 0;
        return S_OK;
    }
};

inline HRESULT IDiaSymbol::findChildren(enum SymTagEnum symtag, LPCOLESTR name, DWORD, IDiaEnumSymbols **ppResult)
{
    if (!ppResult) return E_INVALIDARG;
    g_fd.enums.emplace_back(new IDiaEnumSymbols);
    IDiaEnumSymbols *e = g_fd.enums.back().get();
    for (DWORD c : children) {
        if (c >= g_fd.syms.size()) continue;
        IDiaSymbol *s = g_fd.syms[c].get();
        if (symtag != SymTagNull) {
            DWORD tag = 0;
            if (s->get_symTag(&tag) != S_OK || tag != (DWORD)symtag) continue;
        }
        if (name) {
            std::u16string n;
            for (const WCHAR *q = name; *q; q++) n.push_back((char16_t)*q);
            if (!s->props[P_name].set || s->props[P_name].str != n) continue;
        }
        e->items.push_back(s);
    }
    *ppResult = e;
    return S_OK;
}

// Decode a serialized symbol tree (format at the top of this file) into g_fd.
inline void fd_decode_ops(const uint8_t *d, size_t n)
{
    g_fd.syms.clear();
    g_fd.enums.clear();
    g_fd.syms.emplace_back(new IDiaSymbol);
    DWORD cur = 0;
    size_t i = 0;
    bool claimed[FD_MAX_SYMS] = {};
    auto rd = [&](size_t w, uint64_t *v) {
        if (n - i < w) return false;
        *v = 0;
        for (size_t k = 0; k < w; k++) *v |= (uint64_t)d[i + k] << (8 * k);
        i += w;
        return true;
    };
    while (i < n) {
        uint8_t op = d[i++];
        uint64_t v = 0;
        if (op == 0xFF) {
            if (g_fd.syms.size() >= FD_MAX_SYMS) continue;
            g_fd.syms.emplace_back(new IDiaSymbol);
            cur = (DWORD)g_fd.syms.size() - 1;
            g_fd.syms[cur]->index = cur;
            continue;
        }
        if (op == 0xFE) {
            if (!rd(1, &v)) break;
            // children may name symbols defined later; unresolved ones are skipped by findChildren
            if (v <= cur || v >= FD_MAX_SYMS || claimed[v]) continue;
            claimed[v] = true;
            g_fd.syms[cur]->children.push_back((DWORD)v);
            continue;
        }
        if (op >= P_COUNT) continue;
        FdValue &pv = g_fd.syms[cur]->props[op];
        switch (fd_prop_kind[op]) {
            case K_BOOL:
            case K_U8:
                if (!rd(1, &v)) return;
                pv.num = v;
                break;
            case K_U16:
                if (!rd(2, &v)) return;
                pv.num = v;
                break;
            case K_U32:
                if (!rd(4, &v)) return;
                pv.num = v;
                break;
            case K_I32:
                if (!rd(4, &v)) return;
                pv.num = (uint64_t)(int64_t)(int32_t)v;
                break;
            case K_U64:
            case K_I64:
                if (!rd(8, &v)) return;
                pv.num = v;
                break;
            case K_STR: {
                if (!rd(1, &v)) return;
                if (n - i < v) return;
                pv.str.assign(d + i, d + i + v);
                i += v;
                break;
            }
            case K_REF:
                if (!rd(1, &v)) return;
                if (v <= cur) continue;  // references point forward only (no cycles)
                pv.num = v;
                break;
            case K_VARIANT: {
                static const VARTYPE vts[] = {VT_UI1, VT_UI2, VT_UI4, VT_UINT, VT_INT, VT_I1, VT_I2, VT_I4};
                uint64_t sel = 0;
                if (!rd(1, &sel) || !rd(4, &v)) return;
                pv.var = VARIANT{};
                pv.var.vt = vts[sel % 8];
                pv.var.llVal = 0;
                pv.var.ulVal = (ULONG)v;
                break;
            }
            case K_GUID:
                if (n - i < sizeof(GUID)) return;
                memcpy(&pv.guid, d + i, sizeof(GUID));
                i += sizeof(GUID);
                break;
        }
        pv.set = true;
    }
}

// DIA contract the decoder enforces: a pointer or array type always has an element type
// (IDiaSymbol::get_type is S_OK; "void *" points at the btVoid base type). Such symbols without a
// resolvable type get an implicit trailing "void" base type, as DIA would report.
inline void fd_decode(const uint8_t *d, size_t n)
{
    fd_decode_ops(d, n);
    size_t count = g_fd.syms.size();
    DWORD voidIdx = 0;
    for (size_t k = 0; k < count; k++) {
        IDiaSymbol *s = g_fd.syms[k].get();
        DWORD tag = 0;
        if (s->get_symTag(&tag) != S_OK || (tag != SymTagPointerType && tag != SymTagArrayType)) continue;
        if (s->props[P_type].set && s->props[P_type].num < count) continue;
        if (!voidIdx) {
            g_fd.syms.emplace_back(new IDiaSymbol);
            voidIdx = (DWORD)g_fd.syms.size() - 1;
            IDiaSymbol *v = g_fd.syms[voidIdx].get();
            v->index = voidIdx;
            v->props[P_symTag].set = true;
            v->props[P_symTag].num = SymTagBaseType;
            v->props[P_baseType].set = true;
            v->props[P_baseType].num = btVoid;
        }
        s->props[P_type].set = true;
        s->props[P_type].num = voidIdx;
    }
}

class IDiaSession {
public:
    ULONG AddRef() { return 1; }
    ULONG Release() { return 1; }
    HRESULT get_globalScope(IDiaSymbol **pRetVal)
    {
        if (!pRetVal) return E_INVALIDARG;
        *pRetVal = g_fd.syms[0].get();
        return S_OK;
    }
    HRESULT symbolById(DWORD id, IDiaSymbol **ppSymbol)
    {
        if (!ppSymbol) return E_INVALIDARG;
        if (id == 0 || id > g_fd.syms.size()) return S_FALSE;
        *ppSymbol = g_fd.syms[id - 1].get();
        return S_OK;
    }
};

class IDiaDataSource {
public:
    IDiaSession session;
    ULONG AddRef() { return 1; }
    ULONG Release() { return 1; }
    HRESULT loadDataFromPdb(LPCOLESTR pdbPath)
    {
        std::string path;
        for (const WCHAR *q = pdbPath; *q; q++) path.push_back((char)*q);
        FILE *f = fopen(path.c_str(), "rb");
        if (!f) return E_FAIL;
        std::vector<uint8_t> buf;
        uint8_t tmp[4096];
        size_t r;
        while ((r = fread(tmp, 1, sizeof(tmp), f)) > 0) buf.insert(buf.end(), tmp, tmp + r);
        fclose(f);
        fd_decode(buf.data(), buf.size());
        return S_OK;
    }
    HRESULT openSession(IDiaSession **ppSession)
    {
        if (!ppSession) return E_INVALIDARG;
        *ppSession = &session;
        return S_OK;
    }
};

inline IDiaDataSource g_fd_source;

// diaCreate.cpp's NoRegCoCreate loads msdia140.dll; here it hands out the fake data source.
inline HRESULT NoRegCoCreate(const WCHAR *, const CLSID &, const IID &, void **ppv)
{
    *ppv = &g_fd_source;
    return S_OK;
}

#endif
