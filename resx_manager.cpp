#define _WIN32_WINNT 0x0601
#define UNICODE
#define _UNICODE

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstdint>
#include <cstdio>

#ifndef LVS_EX_DOUBLEBUFFER
#define LVS_EX_DOUBLEBUFFER 0x00010000
#endif

#define ID_BTN_OPEN        101
#define ID_BTN_SAVE        102
#define ID_BTN_UNPACK_NEAR 103
#define ID_BTN_UNPACK_DIR  104
#define ID_BTN_MAXIMIZE    105
#define ID_BTN_UP          106
#define ID_BTN_ADD_FILE    107
#define ID_BTN_DEL         108
#define ID_LISTVIEW        109
#define ID_PROGRESS        110
#define ID_EDIT_INLINE     111

struct ResxItem {
    std::wstring fullName;
    std::wstring type;
    std::wstring mimeType;
    std::wstring rawValue;
    std::vector<uint8_t> binaryData;
    bool isBinary;
    bool isFileRef;
    std::wstring fileRefPath;
};

struct DisplayEntry {
    std::wstring name;
    bool isFolder;
    int itemIndex;
    size_t sizeBytes;
    std::wstring typeDesc;
};
HINSTANCE g_hInst;
HWND g_hWnd, g_hList, g_hProgress, g_hEditInline = NULL;
HWND g_btnOpen, g_btnSave, g_btnUnpackNear, g_btnUnpackDir, g_btnMax, g_btnUp, g_btnAdd, g_btnDel;
HFONT g_hFontMain, g_hFontBold, g_hFontTitle;
HBRUSH g_brBg, g_brListBg;

std::wstring g_currentResxPath;
std::wstring g_currentFolder;
std::vector<ResxItem> g_items;
std::vector<DisplayEntry> g_viewEntries;

std::vector<std::vector<ResxItem> > g_undoStack;
std::vector<std::vector<ResxItem> > g_redoStack;
std::vector<ResxItem> g_clipboard;

bool g_isMaximizedCustom = false;
RECT g_restoreRect = {100, 100, 1060, 680};
int g_hoverBtnId = 0;
int g_editItemRow = -1;

std::wstring IntToWStr(size_t val) {
    wchar_t buf[32];
    snwprintf(buf, 32, L"%u", (unsigned int)val);
    return buf;
}

std::wstring Utf8ToWide(const std::string& str) {
    if (str.empty()) return L"";
    int sz = MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), NULL, 0);
    std::wstring res(sz, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), &res[0], sz);
    return res;
}

std::string WideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int sz = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), (int)wstr.size(), NULL, 0, NULL, NULL);
    std::string res(sz, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.data(), (int)wstr.size(), &res[0], sz, NULL, NULL);
    return res;
}
void LayoutControls(int w, int h);
std::string Base64Encode(const std::vector<uint8_t>& data) {
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4 + (data.size() / 57) * 2);
    size_t lineLen = 0;
    for (size_t i = 0; i < data.size(); i += 3) {
        uint32_t val = (uint32_t)data[i] << 16;
        if (i + 1 < data.size()) val |= (uint32_t)data[i + 1] << 8;
        if (i + 2 < data.size()) val |= (uint32_t)data[i + 2];
        out.push_back(tbl[(val >> 18) & 0x3F]);
        out.push_back(tbl[(val >> 12) & 0x3F]);
        out.push_back((i + 1 < data.size()) ? tbl[(val >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < data.size()) ? tbl[val & 0x3F] : '=');
        lineLen += 4;
        if (lineLen >= 76) {
            out += "\r\n        ";
            lineLen = 0;
        }
    }
    return out;
}

std::vector<uint8_t> Base64Decode(const std::wstring& b64) {
    static int dec[256];
    static bool init = false;
    if (!init) {
        for (int i = 0; i < 256; i++) dec[i] = -1;
        const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; i++) dec[(unsigned char)tbl[i]] = i;
        init = true;
    }
    std::vector<uint8_t> out;
    uint32_t val = 0;
    int bits = -8;
    for (size_t k = 0; k < b64.size(); ++k) {
        wchar_t wc = b64[k];
        if (wc > 127) continue;
        int d = dec[(unsigned char)wc];
        if (d == -1) continue;
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 0) {
            out.push_back((uint8_t)((val >> bits) & 0xFF));
            bits -= 8;
        }
    }
    return out;
}
std::wstring XmlUnescape(const std::wstring& s) {
    std::wstring res;
    res.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'&') {
            if (s.compare(i, 4, L"&lt;") == 0) { res += L'<'; i += 3; }
            else if (s.compare(i, 4, L"&gt;") == 0) { res += L'>'; i += 3; }
            else if (s.compare(i, 5, L"&amp;") == 0) { res += L'&'; i += 4; }
            else if (s.compare(i, 6, L"&quot;") == 0) { res += L'"'; i += 5; }
            else if (s.compare(i, 6, L"&apos;") == 0) { res += L'\''; i += 5; }
            else res += s[i];
        } else {
            res += s[i];
        }
    }
    return res;
}

std::wstring XmlEscape(const std::wstring& s) {
    std::wstring res;
    res.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        wchar_t c = s[i];
        switch (c) {
            case L'<': res += L"&lt;"; break;
            case L'>': res += L"&gt;"; break;
            case L'&': res += L"&amp;"; break;
            case L'"': res += L"&quot;"; break;
            case L'\'': res += L"&apos;"; break;
            default: res += c; break;
        }
    }
    return res;
}

std::wstring GetAttr(const std::wstring& tag, const std::wstring& attrName) {
    std::wstring key = attrName + L"=";
    size_t pos = tag.find(key);
    if (pos == std::wstring::npos) return L"";
    pos += key.size();
    if (pos >= tag.size()) return L"";
    wchar_t quote = tag[pos];
    if (quote != L'"' && quote != L'\'') return L"";
    size_t end = tag.find(quote, pos + 1);
    if (end == std::wstring::npos) return L"";
    return XmlUnescape(tag.substr(pos + 1, end - pos - 1));
}
std::wstring NormalizeSlashes(std::wstring s) {
    for (size_t i = 0; i < s.size(); ++i) if (s[i] == L'\\') s[i] = L'/';
    while (!s.empty() && s[0] == L'/') s.erase(s.begin());
    return s;
}

void PushUndo() {
    g_undoStack.push_back(g_items);
    if (g_undoStack.size() > 40) g_undoStack.erase(g_undoStack.begin());
    g_redoStack.clear();
}

void DoUndo() {
    if (g_undoStack.empty()) return;
    g_redoStack.push_back(g_items);
    g_items = g_undoStack.back();
    g_undoStack.pop_back();
}

void DoRedo() {
    if (g_redoStack.empty()) return;
    g_undoStack.push_back(g_items);
    g_items = g_redoStack.back();
    g_redoStack.pop_back();
}

std::wstring FormatSize(size_t bytes) {
    wchar_t buf[64];
    if (bytes < 1024) snwprintf(buf, 64, L"%u Б", (unsigned int)bytes);
    else if (bytes < 1024 * 1024) snwprintf(buf, 64, L"%.1f КБ", bytes / 1024.0);
    else snwprintf(buf, 64, L"%.2f МБ", bytes / (1024.0 * 1024.0));
    return buf;
}

void RefreshListView() {
    ListView_DeleteAllItems(g_hList);
    g_viewEntries.clear();

    std::set<std::wstring> folders;
    std::vector<DisplayEntry> files;
    std::wstring prefix = g_currentFolder.empty() ? L"" : (g_currentFolder + L"/");

    for (size_t i = 0; i < g_items.size(); ++i) {
        std::wstring norm = NormalizeSlashes(g_items[i].fullName);
        if (!prefix.empty() && norm.compare(0, prefix.size(), prefix) != 0) continue;
        std::wstring rest = norm.substr(prefix.size());
        if (rest.empty()) continue;

        size_t slash = rest.find(L'/');
        if (slash != std::wstring::npos) {
            folders.insert(rest.substr(0, slash));
        } else {
            DisplayEntry de;
            de.name = rest;
            de.isFolder = false;
            de.itemIndex = (int)i;
            if (g_items[i].isBinary) {
                de.sizeBytes = g_items[i].binaryData.size();
                de.typeDesc = g_items[i].type.empty() ? L"Бинарный файл (Base64)" : g_items[i].type;
            } else {
                de.sizeBytes = WideToUtf8(g_items[i].rawValue).size();
                de.typeDesc = g_items[i].type.empty() ? L"Строка / Текст" : g_items[i].type;
            }
            files.push_back(de);
        }
    }

    for (std::set<std::wstring>::iterator it = folders.begin(); it != folders.end(); ++it) {
        DisplayEntry de;
        de.name = L"[Папка] " + *it;
        de.isFolder = true;
        de.itemIndex = -1;
        de.sizeBytes = 0;
        de.typeDesc = L"Папка ресурсов";
        g_viewEntries.push_back(de);
    }

    for (size_t i = 0; i < files.size(); ++i) {
        files[i].name = L"[Файл] " + files[i].name;
        g_viewEntries.push_back(files[i]);
    }

    for (size_t i = 0; i < g_viewEntries.size(); ++i) {
        LVITEMW lvi = {0};
        lvi.mask = LVIF_TEXT;
        lvi.iItem = (int)i;
        lvi.pszText = (LPWSTR)g_viewEntries[i].name.c_str();
        ListView_InsertItem(g_hList, &lvi);
        ListView_SetItemText(g_hList, (int)i, 1, (LPWSTR)g_viewEntries[i].typeDesc.c_str());
        std::wstring szStr = g_viewEntries[i].isFolder ? L"—" : FormatSize(g_viewEntries[i].sizeBytes);
        ListView_SetItemText(g_hList, (int)i, 2, (LPWSTR)szStr.c_str());
    }
    InvalidateRect(g_hWnd, NULL, FALSE);
}
bool LoadResxFile(const std::wstring& path) {
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    DWORD sz = GetFileSize(hFile, NULL);
    std::string buf(sz, 0);
    DWORD readBytes = 0;
    if (sz > 0) ReadFile(hFile, &buf[0], sz, &readBytes, NULL);
    CloseHandle(hFile);

    std::wstring xml;
    if (buf.size() >= 2 && (unsigned char)buf[0] == 0xFF && (unsigned char)buf[1] == 0xFE) {
        size_t wlen = (buf.size() - 2) / 2;
        xml.resize(wlen);
        memcpy(&xml[0], buf.data() + 2, wlen * 2);
    } else if (buf.size() >= 3 && (unsigned char)buf[0] == 0xEF && (unsigned char)buf[1] == 0xBB && (unsigned char)buf[2] == 0xBF) {
        xml = Utf8ToWide(buf.substr(3));
    } else {
        xml = Utf8ToWide(buf);
    }

    g_items.clear();
    g_undoStack.clear();
    g_redoStack.clear();
    g_currentFolder.clear();
    g_currentResxPath = path;

    size_t pos = 0;
    while ((pos = xml.find(L"<data", pos)) != std::wstring::npos) {
        size_t tagEnd = xml.find(L'>', pos);
        if (tagEnd == std::wstring::npos) break;
        std::wstring openTag = xml.substr(pos, tagEnd - pos + 1);
        size_t closeTag = xml.find(L"</data>", tagEnd);
        if (closeTag == std::wstring::npos) break;

        std::wstring inner = xml.substr(tagEnd + 1, closeTag - tagEnd - 1);
        ResxItem item;
        item.fullName = GetAttr(openTag, L"name");
        item.type = GetAttr(openTag, L"type");
        item.mimeType = GetAttr(openTag, L"mimetype");
        item.isBinary = false;
        item.isFileRef = false;

        size_t vStart = inner.find(L"<value");
        if (vStart != std::wstring::npos) vStart = inner.find(L'>', vStart);
        size_t vEnd = inner.find(L"</value>");
        std::wstring valContent;
        if (vStart != std::wstring::npos && vEnd != std::wstring::npos && vEnd > vStart) {
            valContent = inner.substr(vStart + 1, vEnd - (vStart + 1));
        }

        if (item.type.find(L"ResXFileRef") != std::wstring::npos) {
            item.isFileRef = true;
            item.rawValue = XmlUnescape(valContent);
            size_t semi = item.rawValue.find(L';');
            std::wstring relPath = (semi != std::wstring::npos) ? item.rawValue.substr(0, semi) : item.rawValue;
            size_t lastSlash = path.find_last_of(L"\\/");
            std::wstring baseDir = (lastSlash != std::wstring::npos) ? path.substr(0, lastSlash + 1) : L"";
            std::wstring fullRef = baseDir + relPath;
            HANDLE hRef = CreateFileW(fullRef.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            if (hRef != INVALID_HANDLE_VALUE) {
                DWORD rSz = GetFileSize(hRef, NULL);
                item.binaryData.resize(rSz);
                DWORD rb = 0;
                if (rSz > 0) ReadFile(hRef, item.binaryData.data(), rSz, &rb, NULL);
                CloseHandle(hRef);
                item.isBinary = true;
            }
        } else if (!item.mimeType.empty() || item.type.find(L"Byte") != std::wstring::npos ||
                   item.type.find(L"Bitmap") != std::wstring::npos || item.type.find(L"Icon") != std::wstring::npos ||
                   item.type.find(L"MemoryStream") != std::wstring::npos) {
            item.isBinary = true;
            item.binaryData = Base64Decode(valContent);
        } else {
            item.rawValue = XmlUnescape(valContent);
        }

        if (!item.fullName.empty()) g_items.push_back(item);
        pos = closeTag + 7;
    }
    RefreshListView();
    return true;
}
bool SaveResxFile(const std::wstring& path) {
    std::wstring xml;
    xml += L"<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n";
    xml += L"<root>\r\n";
    xml += L"  <resheader name=\"resmimetype\">\r\n    <value>text/microsoft-resx</value>\r\n  </resheader>\r\n";
    xml += L"  <resheader name=\"version\">\r\n    <value>2.0</value>\r\n  </resheader>\r\n";
    xml += L"  <resheader name=\"reader\">\r\n    <value>System.Resources.ResXResourceReader, System.Windows.Forms, Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089</value>\r\n  </resheader>\r\n";
    xml += L"  <resheader name=\"writer\">\r\n    <value>System.Resources.ResXResourceWriter, System.Windows.Forms, Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089</value>\r\n  </resheader>\r\n";

    for (size_t i = 0; i < g_items.size(); ++i) {
        const ResxItem& item = g_items[i];
        xml += L"  <data name=\"" + XmlEscape(item.fullName) + L"\"";
        if (item.isBinary) {
            std::wstring tp = item.type.empty() ? L"System.Byte[], mscorlib, Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089" : item.type;
            if (tp.find(L"ResXFileRef") != std::wstring::npos) {
                tp = L"System.Byte[], mscorlib, Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089";
            }
            xml += L" type=\"" + XmlEscape(tp) + L"\"";
            if (!item.mimeType.empty() && item.type.find(L"ResXFileRef") == std::wstring::npos) {
                xml += L" mimetype=\"" + XmlEscape(item.mimeType) + L"\"";
            }
            xml += L">\r\n    <value>\r\n        ";
            xml += Utf8ToWide(Base64Encode(item.binaryData));
            xml += L"\r\n    </value>\r\n  </data>\r\n";
        } else {
            if (!item.type.empty()) xml += L" type=\"" + XmlEscape(item.type) + L"\"";
            xml += L" xml:space=\"preserve\">\r\n    <value>" + XmlEscape(item.rawValue) + L"</value>\r\n  </data>\r\n";
        }
    }
    xml += L"</root>\r\n";

    std::string utf8 = WideToUtf8(xml);
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    WriteFile(hFile, utf8.data(), (DWORD)utf8.size(), &written, NULL);
    CloseHandle(hFile);
    g_currentResxPath = path;
    InvalidateRect(g_hWnd, NULL, FALSE);
    return true;
}

std::wstring GuessExtension(const ResxItem& item) {
    std::wstring lowerName = item.fullName;
    for (size_t i = 0; i < lowerName.size(); ++i) lowerName[i] = towlower(lowerName[i]);
    size_t dot = lowerName.find_last_of(L'.');
    size_t slash = lowerName.find_last_of(L"\\/");
    if (dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash)) {
        return L"";
    }
    if (item.binaryData.size() >= 4) {
        if (item.binaryData[0] == 0x89 && item.binaryData[1] == 0x50 && item.binaryData[2] == 0x4E && item.binaryData[3] == 0x47) return L".png";
        if (item.binaryData[0] == 0xFF && item.binaryData[1] == 0xD8) return L".jpg";
        if (item.binaryData[0] == 0x47 && item.binaryData[1] == 0x49 && item.binaryData[2] == 0x46) return L".gif";
        if (item.binaryData[0] == 0x42 && item.binaryData[1] == 0x4D) return L".bmp";
        if (item.binaryData[0] == 0x00 && item.binaryData[1] == 0x00 && item.binaryData[2] == 0x01 && item.binaryData[3] == 0x00) return L".ico";
        if (item.binaryData[0] == 0x52 && item.binaryData[1] == 0x49 && item.binaryData[2] == 0x46 && item.binaryData[3] == 0x46) return L".wav";
        if (item.binaryData[0] == 0x4D && item.binaryData[1] == 0x5A) return L".exe";
        if (item.binaryData[0] == 0x50 && item.binaryData[1] == 0x4B) return L".zip";
    }
    if (!item.isBinary) return L".txt";
    return L".bin";
}
void EnsureDirectories(const std::wstring& filePath) {
    for (size_t i = 0; i < filePath.size(); ++i) {
        if (filePath[i] == L'\\' || filePath[i] == L'/') {
            std::wstring sub = filePath.substr(0, i);
            CreateDirectoryW(sub.c_str(), NULL);
        }
    }
}

void UnpackAllTo(const std::wstring& targetDir) {
    if (g_items.empty()) {
        MessageBoxW(g_hWnd, L"Нет ресурсов для распаковки.", L"Информация", MB_ICONINFORMATION);
        return;
    }
    SendMessageW(g_hProgress, PBM_SETRANGE, 0, MAKELPARAM(0, (int)g_items.size()));
    SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);

    int okCount = 0;
    for (size_t i = 0; i < g_items.size(); ++i) {
        std::wstring rel = NormalizeSlashes(g_items[i].fullName);
        for (size_t j = 0; j < rel.size(); ++j) {
            if (rel[j] == L'/') rel[j] = L'\\';
            else if (rel[j] == L':' || rel[j] == L'*' || rel[j] == L'?' || rel[j] == L'"' || rel[j] == L'<' || rel[j] == L'>' || rel[j] == L'|') rel[j] = L'_';
        }
        std::wstring outPath = targetDir + L"\\" + rel + GuessExtension(g_items[i]);
        EnsureDirectories(outPath);

        HANDLE hFile = CreateFileW(outPath.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hFile != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            if (g_items[i].isBinary) {
                if (!g_items[i].binaryData.empty())
                    WriteFile(hFile, g_items[i].binaryData.data(), (DWORD)g_items[i].binaryData.size(), &written, NULL);
            } else {
                std::string u8 = WideToUtf8(g_items[i].rawValue);
                if (!u8.empty())
                    WriteFile(hFile, u8.data(), (DWORD)u8.size(), &written, NULL);
            }
            CloseHandle(hFile);
            okCount++;
        }
        SendMessageW(g_hProgress, PBM_SETPOS, (WPARAM)(i + 1), 0);
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    wchar_t msgBuf[256];
    snwprintf(msgBuf, 256, L"Успешно распаковано файлов: %d из %d\nПапка: %s", okCount, (int)g_items.size(), targetDir.c_str());
    MessageBoxW(g_hWnd, msgBuf, L"Распаковка завершена", MB_ICONINFORMATION);
    SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
}

void AddExternalFile(const std::wstring& filePath) {
    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return;
    DWORD sz = GetFileSize(hFile, NULL);
    std::vector<uint8_t> data(sz);
    DWORD rb = 0;
    if (sz > 0) ReadFile(hFile, data.data(), sz, &rb, NULL);
    CloseHandle(hFile);

    size_t slash = filePath.find_last_of(L"\\/");
    std::wstring fname = (slash != std::wstring::npos) ? filePath.substr(slash + 1) : filePath;
    std::wstring resName = g_currentFolder.empty() ? fname : (g_currentFolder + L"/" + fname);

    PushUndo();
    ResxItem item;
    item.fullName = resName;
    item.type = L"System.Byte[], mscorlib, Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089";
    item.isBinary = true;
    item.isFileRef = false;
    item.binaryData = data;
    g_items.push_back(item);
    RefreshListView();
}
void ToggleMaximizeWindow() {
    if (!g_isMaximizedCustom) {
        GetWindowRect(g_hWnd, &g_restoreRect);
        HMONITOR hMon = MonitorFromWindow(g_hWnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = {sizeof(mi)};
        GetMonitorInfoW(hMon, &mi);
        SetWindowPos(g_hWnd, NULL, mi.rcWork.left, mi.rcWork.top,
                     mi.rcWork.right - mi.rcWork.left, mi.rcWork.bottom - mi.rcWork.top, SWP_NOZORDER);
        SetWindowTextW(g_btnMax, L"Свернуть в окно");
        g_isMaximizedCustom = true;
    } else {
        SetWindowPos(g_hWnd, NULL, g_restoreRect.left, g_restoreRect.top,
                     g_restoreRect.right - g_restoreRect.left, g_restoreRect.bottom - g_restoreRect.top, SWP_NOZORDER);
        SetWindowTextW(g_btnMax, L"Развернуть");
        g_isMaximizedCustom = false;
    }
    RECT rcClient;
    GetClientRect(g_hWnd, &rcClient);
    LayoutControls(rcClient.right, rcClient.bottom);
    RedrawWindow(g_hWnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}
void StartInlineRename(int row) {
    if (row < 0 || row >= (int)g_viewEntries.size()) return;
    if (g_viewEntries[row].isFolder) return;

    RECT rc;
    ListView_GetSubItemRect(g_hList, row, 0, LVIR_LABEL, &rc);
    g_editItemRow = row;
    std::wstring curName = g_viewEntries[row].name.substr(7);

    g_hEditInline = CreateWindowExW(0, L"EDIT", curName.c_str(),
                                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_BORDER,
                                    rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                                    g_hList, (HMENU)ID_EDIT_INLINE, g_hInst, NULL);
    SendMessageW(g_hEditInline, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
    SendMessageW(g_hEditInline, EM_SETSEL, 0, -1);
    SetFocus(g_hEditInline);
}

void CommitInlineRename() {
    if (!g_hEditInline) return;
    wchar_t buf[512] = {0};
    GetWindowTextW(g_hEditInline, buf, 511);
    DestroyWindow(g_hEditInline);
    g_hEditInline = NULL;

    std::wstring newName = buf;
    if (!newName.empty() && g_editItemRow >= 0 && g_editItemRow < (int)g_viewEntries.size()) {
        int idx = g_viewEntries[g_editItemRow].itemIndex;
        if (idx >= 0 && idx < (int)g_items.size()) {
            PushUndo();
            g_items[idx].fullName = g_currentFolder.empty() ? newName : (g_currentFolder + L"/" + newName);
            RefreshListView();
        }
    }
    g_editItemRow = -1;
}

INT_PTR CALLBACK TextEditDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    static int itemIdx = -1;
    switch (msg) {
    case WM_INITDIALOG: {
        itemIdx = (int)lParam;
        SetWindowTextW(hDlg, (L"Редактирование: " + g_items[itemIdx].fullName).c_str());
        HWND hEdit = GetDlgItem(hDlg, 1001);
        SendMessageW(hEdit, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
        SetWindowTextW(hEdit, g_items[itemIdx].rawValue.c_str());
        return TRUE;
    }
    case WM_CTLCOLORDLG:
        return (INT_PTR)g_brBg;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wParam, RGB(230, 232, 238));
        SetBkColor((HDC)wParam, RGB(34, 37, 46));
        return (INT_PTR)g_brListBg;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK) {
            HWND hEdit = GetDlgItem(hDlg, 1001);
            int len = GetWindowTextLengthW(hEdit);
            std::wstring txt(len, 0);
            if (len > 0) GetWindowTextW(hEdit, &txt[0], len + 1);
            PushUndo();
            g_items[itemIdx].rawValue = txt;
            EndDialog(hDlg, IDOK);
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL) {
            EndDialog(hDlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

void OpenTextEditor(int idx) {
    std::vector<uint8_t> dlgTemplate(1024, 0);
    DLGTEMPLATE* dt = (DLGTEMPLATE*)dlgTemplate.data();
    dt->style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | WS_VISIBLE;
    dt->cdit = 3;
    dt->cx = 320;
    dt->cy = 200;

    uint8_t* ptr = dlgTemplate.data() + sizeof(DLGTEMPLATE) + 6;
    auto addCtrl = [&](DWORD style, short x, short y, short cx, short cy, WORD id, WORD cls, const wchar_t* txt) {
        while ((uintptr_t)ptr % 4 != 0) ptr++;
        DLGITEMTEMPLATE* dit = (DLGITEMTEMPLATE*)ptr;
        dit->style = style | WS_CHILD | WS_VISIBLE;
        dit->x = x; dit->y = y; dit->cx = cx; dit->cy = cy; dit->id = id;
        ptr += sizeof(DLGITEMTEMPLATE);
        *(WORD*)ptr = 0xFFFF; ptr += 2;
        *(WORD*)ptr = cls; ptr += 2;
        size_t len = (wcslen(txt) + 1) * 2;
        memcpy(ptr, txt, len); ptr += len;
        *(WORD*)ptr = 0; ptr += 2;
    };

    addCtrl(ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | WS_BORDER, 8, 8, 304, 160, 1001, 0x0081, L"");
    addCtrl(BS_DEFPUSHBUTTON, 198, 174, 55, 18, IDOK, 0x0080, L"Сохранить");
    addCtrl(BS_PUSHBUTTON, 257, 174, 55, 18, IDCANCEL, 0x0080, L"Отмена");

    if (DialogBoxIndirectParamW(g_hInst, dt, g_hWnd, TextEditDlgProc, (LPARAM)idx) == IDOK) {
        RefreshListView();
    }
}
void CopySelected() {
    g_clipboard.clear();
    int i = -1;
    while ((i = ListView_GetNextItem(g_hList, i, LVNI_SELECTED)) != -1) {
        if (!g_viewEntries[i].isFolder) g_clipboard.push_back(g_items[g_viewEntries[i].itemIndex]);
    }
}

void PasteClipboard() {
    if (g_clipboard.empty()) return;
    PushUndo();
    for (size_t i = 0; i < g_clipboard.size(); ++i) {
        ResxItem item = g_clipboard[i];
        size_t slash = item.fullName.find_last_of(L"\\/");
        std::wstring base = (slash != std::wstring::npos) ? item.fullName.substr(slash + 1) : item.fullName;
        item.fullName = g_currentFolder.empty() ? (base + L"_copy") : (g_currentFolder + L"/" + base + L"_copy");
        g_items.push_back(item);
    }
    RefreshListView();
}

void DeleteSelected() {
    std::vector<int> toDel;
    int i = -1;
    while ((i = ListView_GetNextItem(g_hList, i, LVNI_SELECTED)) != -1) {
        if (!g_viewEntries[i].isFolder) toDel.push_back(g_viewEntries[i].itemIndex);
    }
    if (toDel.empty()) return;
    PushUndo();
    std::sort(toDel.rbegin(), toDel.rend());
    for (size_t k = 0; k < toDel.size(); ++k) g_items.erase(g_items.begin() + toDel[k]);
    RefreshListView();
}

void LayoutControls(int w, int h) {
    MoveWindow(g_btnOpen,       16, 52, 125, 32, TRUE);
    MoveWindow(g_btnSave,      149, 52, 125, 32, TRUE);
    MoveWindow(g_btnAdd,       282, 52, 130, 32, TRUE);
    MoveWindow(g_btnDel,       420, 52, 100, 32, TRUE);
    MoveWindow(g_btnUnpackNear,528, 52, 165, 32, TRUE);
    MoveWindow(g_btnUnpackDir, 701, 52, 155, 32, TRUE);
    MoveWindow(g_btnMax,       w - 156, 12, 140, 30, TRUE);
    MoveWindow(g_btnUp,         16, 94, 85, 26, TRUE);
    MoveWindow(g_hList,         16, 128, w - 32, h - 172, TRUE);
    MoveWindow(g_hProgress,     16, h - 32, w - 32, 16, TRUE);
    ListView_SetColumnWidth(g_hList, 0, (int)((w - 36) * 0.55));
    ListView_SetColumnWidth(g_hList, 1, (int)((w - 36) * 0.28));
    ListView_SetColumnWidth(g_hList, 2, (int)((w - 36) * 0.17));
}

void DrawButtonCustom(DRAWITEMSTRUCT* dis) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    COLORREF bg = pressed ? RGB(64, 118, 214) : RGB(42, 46, 58);
    if (dis->CtlID == ID_BTN_UNPACK_NEAR || dis->CtlID == ID_BTN_UNPACK_DIR) {
        bg = pressed ? RGB(46, 135, 95) : RGB(38, 118, 82);
    }
    HBRUSH brParent = CreateSolidBrush(RGB(24, 26, 32));
    FillRect(hdc, &rc, brParent);
    DeleteObject(brParent);
    HBRUSH br = CreateSolidBrush(bg);
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(68, 74, 92));
    HGDIOBJ oldBr = SelectObject(hdc, br);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, 10, 10);
    wchar_t text[128] = {0};
    GetWindowTextW(dis->hwndItem, text, 127);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(240, 242, 248));
    SelectObject(hdc, g_hFontMain);
    DrawTextW(hdc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, oldBr); SelectObject(hdc, oldPen);
    DeleteObject(br); DeleteObject(pen);
}

LRESULT CALLBACK ListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    if (msg == WM_KEYDOWN) {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ctrl && wParam == 'C') { CopySelected(); return 0; }
        if (ctrl && wParam == 'V') { PasteClipboard(); return 0; }
        if (ctrl && wParam == 'Z') { DoUndo(); RefreshListView(); return 0; }
        if (ctrl && wParam == 'Y') { DoRedo(); RefreshListView(); return 0; }
        if (wParam == VK_DELETE) { DeleteSelected(); return 0; }
        if (wParam == VK_F2) {
            int sel = ListView_GetNextItem(g_hList, -1, LVNI_SELECTED);
            if (sel != -1) StartInlineRename(sel);
            return 0;
        }
        if (wParam == VK_BACK && !g_currentFolder.empty()) {
            size_t pos = g_currentFolder.find_last_of(L'/');
            g_currentFolder = (pos == std::wstring::npos) ? L"" : g_currentFolder.substr(0, pos);
            RefreshListView();
            return 0;
        }
        if (wParam == VK_RETURN) {
            int sel = ListView_GetNextItem(g_hList, -1, LVNI_SELECTED);
            if (sel != -1) {
                if (g_viewEntries[sel].isFolder) {
                    std::wstring fname = g_viewEntries[sel].name.substr(8);
                    g_currentFolder = g_currentFolder.empty() ? fname : (g_currentFolder + L"/" + fname);
                    RefreshListView();
                } else if (!g_items[g_viewEntries[sel].itemIndex].isBinary) {
                    OpenTextEditor(g_viewEntries[sel].itemIndex);
                }
            }
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        DragAcceptFiles(hWnd, TRUE);
        g_hFontMain  = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        g_hFontBold  = CreateFontW(16, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        g_hFontTitle = CreateFontW(21, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        g_brBg     = CreateSolidBrush(RGB(24, 26, 32));
        g_brListBg = CreateSolidBrush(RGB(32, 35, 44));
        auto mkBtn = [&](const wchar_t* txt, int id) {
            HWND b = CreateWindowW(L"BUTTON", txt, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 10, 10, hWnd, (HMENU)(INT_PTR)id, g_hInst, NULL);
            SendMessageW(b, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            return b;
        };
        g_btnOpen       = mkBtn(L"Открыть .resx", ID_BTN_OPEN);
        g_btnSave       = mkBtn(L"Сохранить", ID_BTN_SAVE);
        g_btnAdd        = mkBtn(L"Добавить файл", ID_BTN_ADD_FILE);
        g_btnDel        = mkBtn(L"Удалить", ID_BTN_DEL);
        g_btnUnpackNear = mkBtn(L"Рядом с .resx", ID_BTN_UNPACK_NEAR);
        g_btnUnpackDir  = mkBtn(L"В папку...", ID_BTN_UNPACK_DIR);
        g_btnMax        = mkBtn(L"Развернуть", ID_BTN_MAXIMIZE);
        g_btnUp         = mkBtn(L"Назад", ID_BTN_UP);

        g_hList = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS, 0, 0, 100, 100, hWnd, (HMENU)ID_LISTVIEW, g_hInst, NULL);
        ListView_SetExtendedListViewStyle(g_hList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        SendMessageW(g_hList, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
        ListView_SetBkColor(g_hList, RGB(32, 35, 44));
        ListView_SetTextBkColor(g_hList, RGB(32, 35, 44));
        ListView_SetTextColor(g_hList, RGB(232, 235, 242));

        LVCOLUMNW lvc = {0};
        lvc.mask = LVCF_TEXT | LVCF_WIDTH;
        lvc.pszText = (LPWSTR)L"Имя ресурса / Папка"; lvc.cx = 450; ListView_InsertColumn(g_hList, 0, &lvc);
        lvc.pszText = (LPWSTR)L"Тип содержимого"; lvc.cx = 240; ListView_InsertColumn(g_hList, 1, &lvc);
        lvc.pszText = (LPWSTR)L"Размер"; lvc.cx = 130; ListView_InsertColumn(g_hList, 2, &lvc);
        SetWindowSubclass(g_hList, ListSubclassProc, 1, 0);

        g_hProgress = CreateWindowExW(0, PROGRESS_CLASSW, NULL, WS_CHILD | WS_VISIBLE | PBS_SMOOTH, 0, 0, 100, 16, hWnd, (HMENU)ID_PROGRESS, g_hInst, NULL);
        SendMessageW(g_hProgress, PBM_SETBKCOLOR, 0, (LPARAM)RGB(34, 37, 46));
        SendMessageW(g_hProgress, PBM_SETBARCOLOR, 0, (LPARAM)RGB(66, 165, 115));
        return 0;
    }
    case WM_SIZE: LayoutControls(LOWORD(lParam), HIWORD(lParam)); InvalidateRect(hWnd, NULL, FALSE); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC hdc = BeginPaint(hWnd, &ps); RECT rc; GetClientRect(hWnd, &rc);
        HDC memDC = CreateCompatibleDC(hdc); HBITMAP memBmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HGDIOBJ oldBmp = SelectObject(memDC, memBmp); FillRect(memDC, &rc, g_brBg);
        SetBkMode(memDC, TRANSPARENT); SelectObject(memDC, g_hFontTitle); SetTextColor(memDC, RGB(242, 244, 250));
        RECT rcTitle = {18, 12, rc.right - 170, 42};
        std::wstring title = g_currentResxPath.empty() ? L"Менеджер ресурсов .RESX (Перетащите файл сюда)" : (L"RESX: " + g_currentResxPath);
        DrawTextW(memDC, title.c_str(), -1, &rcTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(memDC, g_hFontBold); SetTextColor(memDC, RGB(145, 168, 215));
        RECT rcPath = {110, 94, rc.right - 20, 120};
        std::wstring pathStr = L"Путь: /" + g_currentFolder + L"   |   Элементов: " + IntToWStr(g_viewEntries.size()) + L"   |   Ctrl+C / V / Z / Y, F2, Enter";
        DrawTextW(memDC, pathStr.c_str(), -1, &rcPath, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        BitBlt(hdc, 0, 0, rc.right, rc.bottom, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp); DeleteObject(memBmp); DeleteDC(memDC); EndPaint(hWnd, &ps);
        return 0;
    }
    case WM_DRAWITEM: DrawButtonCustom((DRAWITEMSTRUCT*)lParam); return TRUE;
    case WM_DROPFILES: {
        HDROP hDrop = (HDROP)wParam; UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, NULL, 0);
        for (UINT i = 0; i < count; ++i) {
            wchar_t filePath[MAX_PATH] = {0}; DragQueryFileW(hDrop, i, filePath, MAX_PATH);
            std::wstring path = filePath;
            std::wstring ext = path.size() >= 5 ? path.substr(path.size() - 5) : L"";
            for (size_t k = 0; k < ext.size(); ++k) ext[k] = towlower(ext[k]);
            if (ext == L".resx" || g_currentResxPath.empty()) LoadResxFile(path);
            else AddExternalFile(path);
        }
        DragFinish(hDrop); return 0;
    }
    case WM_NOTIFY: {
        LPNMHDR nm = (LPNMHDR)lParam;
        if (nm->idFrom == ID_LISTVIEW && nm->code == NM_DBLCLK) {
            LPNMITEMACTIVATE ia = (LPNMITEMACTIVATE)lParam;
if (ia->iItem >= 0 && ia->iItem < (int)g_viewEntries.size()) {
if (g_viewEntries[ia->iItem].isFolder) {
std::wstring fname = g_viewEntries[ia->iItem].name.substr(8);
g_currentFolder = g_currentFolder.empty() ? fname : (g_currentFolder + L"/" + fname);
RefreshListView();
} else {
int idx = g_viewEntries[ia->iItem].itemIndex;
if (!g_items[idx].isBinary) OpenTextEditor(idx);
else MessageBoxW(hWnd, L"Это бинарный файл. Нажмите F2 для переименования или распакуйте.", L"Бинарный ресурс", MB_ICONINFORMATION);
}
}
} else if (nm->idFrom == ID_LISTVIEW && nm->code == NM_CLICK && g_hEditInline) CommitInlineRename();
break;
}
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == ID_EDIT_INLINE && HIWORD(wParam) == EN_KILLFOCUS) {
            CommitInlineRename();
        } else if (id == ID_BTN_MAXIMIZE) {
            ToggleMaximizeWindow();
        } else if (id == ID_BTN_UP) {
            if (!g_currentFolder.empty()) {
                size_t pos = g_currentFolder.find_last_of(L'/');
                g_currentFolder = (pos == std::wstring::npos) ? L"" : g_currentFolder.substr(0, pos);
                RefreshListView();
            }
        } else if (id == ID_BTN_OPEN) {
            wchar_t fileBuf[MAX_PATH] = {0};
            OPENFILENAMEW ofn = {sizeof(ofn)};
            ofn.hwndOwner = hWnd;
            ofn.lpstrFilter = L"Файлы ресурсов (*.resx)\0*.resx\0Все файлы (*.*)\0*.*\0";
            ofn.lpstrFile = fileBuf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) LoadResxFile(fileBuf);
        } else if (id == ID_BTN_SAVE) {
            if (g_currentResxPath.empty()) {
                wchar_t fileBuf[MAX_PATH] = L"Resources.resx";
                OPENFILENAMEW ofn = {sizeof(ofn)};
                ofn.hwndOwner = hWnd;
                ofn.lpstrFilter = L"Файлы ресурсов (*.resx)\0*.resx\0";
                ofn.lpstrFile = fileBuf;
                ofn.nMaxFile = MAX_PATH;
                ofn.lpstrDefExt = L"resx";
                ofn.Flags = OFN_OVERWRITEPROMPT;
                if (GetSaveFileNameW(&ofn)) SaveResxFile(fileBuf);
            } else if (SaveResxFile(g_currentResxPath)) {
                MessageBoxW(hWnd, L"Файл .resx успешно сохранен!", L"Сохранение", MB_ICONINFORMATION);
            }
        } else if (id == ID_BTN_ADD_FILE) {
            wchar_t fileBuf[MAX_PATH] = {0};
            OPENFILENAMEW ofn = {sizeof(ofn)};
            ofn.hwndOwner = hWnd;
            ofn.lpstrFilter = L"Все файлы (*.*)\0*.*\0";
            ofn.lpstrFile = fileBuf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) AddExternalFile(fileBuf);
        } else if (id == ID_BTN_DEL) {
            DeleteSelected();
        } else if (id == ID_BTN_UNPACK_NEAR) {
            if (g_currentResxPath.empty()) {
                MessageBoxW(hWnd, L"Сначала откройте файл .resx!", L"Ошибка", MB_ICONWARNING);
            } else {
                size_t slash = g_currentResxPath.find_last_of(L"\\/");
                UnpackAllTo((slash != std::wstring::npos) ? g_currentResxPath.substr(0, slash) : L".");
            }
        } else if (id == ID_BTN_UNPACK_DIR) {
            BROWSEINFOW bi = {0};
            bi.hwndOwner = hWnd;
            bi.lpszTitle = L"Выберите папку для распаковки:";
            bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
            LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
            if (pidl) {
                wchar_t dirBuf[MAX_PATH] = {0};
                if (SHGetPathFromIDListW(pidl, dirBuf)) UnpackAllTo(dirBuf);
                CoTaskMemFree(pidl);
            }
        }
        return 0;
    }
	    case WM_DESTROY: {
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nCmdShow) {
    g_hInst = hInst;
    CoInitialize(NULL);
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.lpszClassName = L"DarkResxManagerClass";
    RegisterClassExW(&wc);

    g_hWnd = CreateWindowExW(0, L"DarkResxManagerClass", L"RESX Менеджер — Тёмная тема",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        100, 100, 980, 620, NULL, NULL, hInst, NULL);

    ShowWindow(g_hWnd, nCmdShow);
    UpdateWindow(g_hWnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (g_hEditInline && msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            CommitInlineRename();
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    return (int)msg.wParam;
}
