#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <fstream>
#include <cstdint>
#include <algorithm>
#include <cstdio>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")

#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

enum ControlID {
    ID_LISTVIEW = 1001,
    ID_BTN_UP,
    ID_BTN_NEW_FOLDER,
    ID_BTN_ADD_FILE,
    ID_BTN_OPEN,
    ID_BTN_RENAME,
    ID_BTN_DELETE,
    ID_BTN_CLONE_FS,
    ID_BTN_CLONE_BAT,
    ID_CHK_ENCRYPT,
    ID_EDIT_PATH
};

struct FsEntry {
    uint64_t id;
    uint64_t parentId;
    bool isFolder;
    bool encrypted;
    uint64_t originalSize;
    std::wstring name;
    std::vector<uint8_t> data;
};

struct ModalPromptState {
    std::wstring title;
    std::wstring value;
    bool accepted;
    HWND hEdit;
    HFONT hFont;
};

struct HiddenSettings {
    uint32_t magic;
    int32_t winX;
    int32_t winY;
    int32_t winW;
    int32_t winH;
    uint8_t maximized;
    uint8_t encryptChecked;
    int32_t col0Width;
    int32_t col1Width;
    int32_t col2Width;
};

static HINSTANCE g_hInst = nullptr;
static HWND g_hMainWnd = nullptr;
static HWND g_hListView = nullptr;
static HWND g_hPathEdit = nullptr;
static HWND g_hChkEncrypt = nullptr;
static HFONT g_hFontUI = nullptr;

static std::vector<FsEntry> g_entries;
static uint64_t g_currentFolderId = 0;
static uint64_t g_nextId = 1;
static std::wstring g_fsFilePath;
static std::wstring g_exeFilePath;

static std::vector<std::vector<FsEntry>> g_undoStack;
static std::vector<std::vector<FsEntry>> g_redoStack;

static const uint8_t CRYPTO_KEY[] = {
    0x53, 0x65, 0x72, 0x67,
    0x65, 0x79, 0x46, 0x53,
    0x21, 0x9A, 0x3C, 0x7E
};

static const wchar_t* HIDDEN_REG_PATH =
L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\CLSID\\{E9B74211-8A4C-4F90-91D2-5C8F03A1B744}\\ShellBag";
void SaveHiddenSettings(const HiddenSettings& cfg) {
    HKEY hKey = nullptr;
    DWORD disp = 0;
    LSTATUS st = RegCreateKeyExW(
        HKEY_CURRENT_USER,
        HIDDEN_REG_PATH,
        0,
        nullptr,
        REG_OPTION_NON_VOLATILE,
        KEY_WRITE,
        nullptr,
        &hKey,
        &disp
    );
    if (st != ERROR_SUCCESS || !hKey) {
        return;
    }

    std::vector<uint8_t> blob(sizeof(HiddenSettings));
    memcpy(blob.data(), &cfg, sizeof(HiddenSettings));
    size_t keyLen = sizeof(CRYPTO_KEY);
    for (size_t i = 0; i < blob.size(); ++i) {
        blob[i] ^= CRYPTO_KEY[i % keyLen];
    }

    RegSetValueExW(
        hKey,
        L"BagMRU",
        0,
        REG_BINARY,
        blob.data(),
        static_cast<DWORD>(blob.size())
    );
    RegCloseKey(hKey);
}

HiddenSettings LoadHiddenSettings() {
    HiddenSettings defCfg = {
        0x53465331,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        940,
        600,
        0,
        1,
        460,
        160,
        220
    };

    HKEY hKey = nullptr;
    LSTATUS st = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        HIDDEN_REG_PATH,
        0,
        KEY_READ,
        &hKey
    );
    if (st != ERROR_SUCCESS || !hKey) {
        return defCfg;
    }

    std::vector<uint8_t> blob(sizeof(HiddenSettings));
    DWORD dataSize = static_cast<DWORD>(blob.size());
    DWORD type = 0;
    st = RegQueryValueExW(
        hKey,
        L"BagMRU",
        nullptr,
        &type,
        blob.data(),
        &dataSize
    );
    RegCloseKey(hKey);

    if (st != ERROR_SUCCESS || type != REG_BINARY || dataSize != sizeof(HiddenSettings)) {
        return defCfg;
    }

    size_t keyLen = sizeof(CRYPTO_KEY);
    for (size_t i = 0; i < blob.size(); ++i) {
        blob[i] ^= CRYPTO_KEY[i % keyLen];
    }

    HiddenSettings loaded = { 0 };
    memcpy(&loaded, blob.data(), sizeof(HiddenSettings));
    if (loaded.magic != 0x53465331) {
        return defCfg;
    }
    if (loaded.winW < 400) loaded.winW = 940;
    if (loaded.winH < 300) loaded.winH = 600;
    if (loaded.col0Width < 60) loaded.col0Width = 460;
    if (loaded.col1Width < 60) loaded.col1Width = 160;
    if (loaded.col2Width < 60) loaded.col2Width = 220;
    return loaded;
}

std::wstring GetExeDirectory() {
    wchar_t buf[MAX_PATH] = { 0 };
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    g_exeFilePath = buf;
    std::wstring path(buf);
    size_t pos = path.find_last_of(L"\\/");
    if (pos != std::wstring::npos) {
        return path.substr(0, pos);
    }
    return L".";
}
std::vector<uint8_t> CompressAndEncrypt(const std::vector<uint8_t>& input) {
    if (input.empty()) {
        std::vector<uint8_t> out(1);
        out[0] = 0x00 ^ CRYPTO_KEY[0];
        return out;
    }

    bool allSame = true;
    uint8_t firstByte = input[0];
    for (size_t i = 1; i < input.size(); ++i) {
        if (input[i] != firstByte) {
            allSame = false;
            break;
        }
    }

    std::vector<uint8_t> packed;
    if (allSame) {
        packed.push_back(firstByte);
    }
    else {
        packed.push_back(0xFE);
        size_t i = 0;
        while (i < input.size()) {
            uint8_t val = input[i];
            uint8_t run = 1;
            while (i + run < input.size() && input[i + run] == val && run < 255) {
                ++run;
            }
            packed.push_back(run);
            packed.push_back(val);
            i += run;
        }
    }

    size_t keyLen = sizeof(CRYPTO_KEY);
    for (size_t i = 0; i < packed.size(); ++i) {
        packed[i] ^= CRYPTO_KEY[i % keyLen];
    }
    return packed;
}

std::vector<uint8_t> DecryptAndDecompress(const std::vector<uint8_t>& input, uint64_t originalSize) {
    if (originalSize == 0) {
        return {};
    }
    if (input.empty()) {
        return std::vector<uint8_t>(static_cast<size_t>(originalSize), 0);
    }

    std::vector<uint8_t> decrypted = input;
    size_t keyLen = sizeof(CRYPTO_KEY);
    for (size_t i = 0; i < decrypted.size(); ++i) {
        decrypted[i] ^= CRYPTO_KEY[i % keyLen];
    }

    if (decrypted.size() == 1) {
        return std::vector<uint8_t>(static_cast<size_t>(originalSize), decrypted[0]);
    }

    std::vector<uint8_t> output;
    output.reserve(static_cast<size_t>(originalSize));
    if (decrypted[0] == 0xFE) {
        for (size_t i = 1; i + 1 < decrypted.size(); i += 2) {
            uint8_t run = decrypted[i];
            uint8_t val = decrypted[i + 1];
            for (uint8_t c = 0; c < run; ++c) {
                if (output.size() < originalSize) {
                    output.push_back(val);
                }
            }
        }
    }
    return output;
}

bool SaveFileSystem(const std::wstring& filePath) {
    std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }

    const char magic[8] = { 'S', 'E', 'R', 'G', 'E', 'Y', 'F', 'S' };
    out.write(magic, 8);
    out.write(reinterpret_cast<const char*>(&g_nextId), sizeof(g_nextId));

    uint64_t count = g_entries.size();
    out.write(reinterpret_cast<const char*>(&count), sizeof(count));

    for (const auto& e : g_entries) {
        out.write(reinterpret_cast<const char*>(&e.id), sizeof(e.id));
        out.write(reinterpret_cast<const char*>(&e.parentId), sizeof(e.parentId));
        uint8_t flags = (e.isFolder ? 1 : 0) | (e.encrypted ? 2 : 0);
        out.write(reinterpret_cast<const char*>(&flags), sizeof(flags));
        out.write(reinterpret_cast<const char*>(&e.originalSize), sizeof(e.originalSize));

        uint64_t nameLen = e.name.size();
        out.write(reinterpret_cast<const char*>(&nameLen), sizeof(nameLen));
        if (nameLen > 0) {
            out.write(reinterpret_cast<const char*>(e.name.data()), nameLen * sizeof(wchar_t));
        }

        uint64_t dataLen = e.data.size();
        out.write(reinterpret_cast<const char*>(&dataLen), sizeof(dataLen));
        if (dataLen > 0) {
            out.write(reinterpret_cast<const char*>(e.data.data()), dataLen);
        }
    }
    return out.good();
}
bool LoadFileSystem(const std::wstring& filePath) {
    std::ifstream in(filePath, std::ios::binary);
    if (!in.is_open()) {
        g_entries.clear();
        g_nextId = 1;
        g_currentFolderId = 0;
        return SaveFileSystem(filePath);
    }

    char magic[8] = { 0 };
    in.read(magic, 8);
    if (std::string(magic, 8) != "SERGEYFS") {
        return false;
    }

    in.read(reinterpret_cast<char*>(&g_nextId), sizeof(g_nextId));
    uint64_t count = 0;
    in.read(reinterpret_cast<char*>(&count), sizeof(count));

    std::vector<FsEntry> loaded;
    loaded.reserve(static_cast<size_t>(std::min<uint64_t>(count, 100000)));

    for (uint64_t i = 0; i < count; ++i) {
        FsEntry e;
        in.read(reinterpret_cast<char*>(&e.id), sizeof(e.id));
        in.read(reinterpret_cast<char*>(&e.parentId), sizeof(e.parentId));
        uint8_t flags = 0;
        in.read(reinterpret_cast<char*>(&flags), sizeof(flags));
        e.isFolder = (flags & 1) != 0;
        e.encrypted = (flags & 2) != 0;
        in.read(reinterpret_cast<char*>(&e.originalSize), sizeof(e.originalSize));

        uint64_t nameLen = 0;
        in.read(reinterpret_cast<char*>(&nameLen), sizeof(nameLen));
        if (nameLen > 0) {
            e.name.resize(static_cast<size_t>(nameLen));
            in.read(reinterpret_cast<char*>(&e.name[0]), nameLen * sizeof(wchar_t));
        }

        uint64_t dataLen = 0;
        in.read(reinterpret_cast<char*>(&dataLen), sizeof(dataLen));
        if (dataLen > 0) {
            e.data.resize(static_cast<size_t>(dataLen));
            in.read(reinterpret_cast<char*>(e.data.data()), dataLen);
        }

        if (!in.good() && !in.eof()) {
            return false;
        }
        loaded.push_back(std::move(e));
    }

    g_entries = std::move(loaded);
    g_currentFolderId = 0;
    return true;
}

std::wstring BuildCurrentPathString() {
    if (g_currentFolderId == 0) {
        return L"SergeyFS:\\";
    }
    std::vector<std::wstring> parts;
    uint64_t cur = g_currentFolderId;
    while (cur != 0) {
        bool found = false;
        for (const auto& e : g_entries) {
            if (e.id == cur) {
                parts.push_back(e.name);
                cur = e.parentId;
                found = true;
                break;
            }
        }
        if (!found) {
            break;
        }
    }
    std::wstring res = L"SergeyFS:\\";
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        res += *it + L"\\";
    }
    return res;
}

void RefreshListView() {
    SetWindowTextW(g_hPathEdit, BuildCurrentPathString().c_str());
    ListView_DeleteAllItems(g_hListView);

    int index = 0;
    for (const auto& e : g_entries) {
        if (e.parentId != g_currentFolderId) {
            continue;
        }

        LVITEMW lvi = { 0 };
        lvi.mask = LVIF_TEXT | LVIF_PARAM;
        lvi.iItem = index;
        lvi.lParam = static_cast<LPARAM>(e.id);
        lvi.pszText = const_cast<LPWSTR>(e.name.c_str());
        int row = ListView_InsertItem(g_hListView, &lvi);

        std::wstring typeStr;
        if (e.isFolder) {
            typeStr = L"Папка";
        }
        else if (e.encrypted) {
            typeStr = L"Файл [Шифр/Сжат]";
        }
        else {
            typeStr = L"Файл";
        }
        ListView_SetItemText(g_hListView, row, 1, const_cast<LPWSTR>(typeStr.c_str()));

        std::wstring sizeStr;
        if (e.isFolder) {
            sizeStr = L"-";
        }
        else {
            sizeStr = std::to_wstring(e.data.size()) + L" Б (исх: " + std::to_wstring(e.originalSize) + L" Б)";
        }
        ListView_SetItemText(g_hListView, row, 2, const_cast<LPWSTR>(sizeStr.c_str()));

        ++index;
    }
}
void PushUndoSnapshot() {
    if (g_undoStack.size() >= 50) {
        g_undoStack.erase(g_undoStack.begin());
    }
    g_undoStack.push_back(g_entries);
    g_redoStack.clear();
}

void PerformUndo() {
    if (g_undoStack.empty()) {
        return;
    }
    g_redoStack.push_back(g_entries);
    g_entries = std::move(g_undoStack.back());
    g_undoStack.pop_back();
    SaveFileSystem(g_fsFilePath);
    RefreshListView();
}

void PerformRedo() {
    if (g_redoStack.empty()) {
        return;
    }
    g_undoStack.push_back(g_entries);
    g_entries = std::move(g_redoStack.back());
    g_redoStack.pop_back();
    SaveFileSystem(g_fsFilePath);
    RefreshListView();
}

LRESULT CALLBACK PromptWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ModalPromptState* state = reinterpret_cast<ModalPromptState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        state = reinterpret_cast<ModalPromptState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));

        HWND hLabel = CreateWindowExW(
            0,
            L"STATIC",
            L"Введите имя (любая длина и любые символы):",
            WS_CHILD | WS_VISIBLE,
            16, 14, 440, 22,
            hwnd,
            nullptr,
            g_hInst,
            nullptr
        );
        SendMessageW(hLabel, WM_SETFONT, reinterpret_cast<WPARAM>(state->hFont), TRUE);

        state->hEdit = CreateWindowExW(
            WS_EX_CLIENTEDGE,
            L"EDIT",
            state->value.c_str(),
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            16, 42, 448, 28,
            hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(101)),
            g_hInst,
            nullptr
        );
        SendMessageW(state->hEdit, WM_SETFONT, reinterpret_cast<WPARAM>(state->hFont), TRUE);
        SendMessageW(state->hEdit, EM_SETLIMITTEXT, 0, 0);

        HWND hOk = CreateWindowExW(
            0,
            L"BUTTON",
            L"ОК",
            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            268, 84, 92, 30,
            hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)),
            g_hInst,
            nullptr
        );
        SendMessageW(hOk, WM_SETFONT, reinterpret_cast<WPARAM>(state->hFont), TRUE);

        HWND hCancel = CreateWindowExW(
            0,
            L"BUTTON",
            L"Отмена",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            372, 84, 92, 30,
            hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)),
            g_hInst,
            nullptr
        );
        SendMessageW(hCancel, WM_SETFONT, reinterpret_cast<WPARAM>(state->hFont), TRUE);

        SetFocus(state->hEdit);
        SendMessageW(state->hEdit, EM_SETSEL, 0, -1);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDOK) {
            int len = GetWindowTextLengthW(state->hEdit);
            std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
            GetWindowTextW(state->hEdit, &buf[0], len + 1);
            buf.resize(static_cast<size_t>(len));
            if (!buf.empty()) {
                state->value = buf;
                state->accepted = true;
                DestroyWindow(hwnd);
            }
            return 0;
        }
        if (id == IDCANCEL) {
            state->accepted = false;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_CLOSE: {
        state->accepted = false;
        DestroyWindow(hwnd);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
bool ShowUnlimitedNameDialog(HWND parent, const std::wstring& title, std::wstring& inOutName) {
    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = PromptWndProc;
    wc.hInstance = g_hInst;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_WINDOW + 1));
    wc.lpszClassName = L"SergeyFSPromptClass";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    ModalPromptState state;
    state.title = title;
    state.value = inOutName;
    state.accepted = false;
    state.hFont = g_hFontUI;

    RECT rcParent;
    GetWindowRect(parent, &rcParent);
    int w = 496;
    int h = 165;
    int x = rcParent.left + (rcParent.right - rcParent.left - w) / 2;
    int y = rcParent.top + (rcParent.bottom - rcParent.top - h) / 2;

    EnableWindow(parent, FALSE);
    HWND hDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        L"SergeyFSPromptClass",
        title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, w, h,
        parent,
        nullptr,
        g_hInst,
        &state
    );
    ShowWindow(hDlg, SW_SHOW);
    UpdateWindow(hDlg);

    MSG msg;
    while (IsWindow(hDlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            SendMessageW(hDlg, WM_COMMAND, IDOK, 0);
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            SendMessageW(hDlg, WM_COMMAND, IDCANCEL, 0);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);

    if (state.accepted) {
        inOutName = state.value;
        return true;
    }
    return false;
}

uint64_t GetSelectedEntryId() {
    int sel = ListView_GetNextItem(g_hListView, -1, LVNI_SELECTED);
    if (sel < 0) {
        return 0;
    }
    LVITEMW lvi = { 0 };
    lvi.mask = LVIF_PARAM;
    lvi.iItem = sel;
    if (ListView_GetItem(g_hListView, &lvi)) {
        return static_cast<uint64_t>(lvi.lParam);
    }
    return 0;
}

FsEntry* FindEntryById(uint64_t id) {
    for (auto& e : g_entries) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

void DeleteEntryRecursive(uint64_t id) {
    std::vector<uint64_t> children;
    for (const auto& e : g_entries) {
        if (e.parentId == id) {
            children.push_back(e.id);
        }
    }
    for (uint64_t childId : children) {
        DeleteEntryRecursive(childId);
    }
    g_entries.erase(
        std::remove_if(
            g_entries.begin(),
            g_entries.end(),
            [id](const FsEntry& e) { return e.id == id; }
        ),
        g_entries.end()
    );
}
std::wstring SanitizeForTempWindowsFile(const std::wstring& virtualName) {
    std::wstring clean;
    for (wchar_t ch : virtualName) {
        if (ch == L'\\' || ch == L'/' || ch == L':' || ch == L'*' ||
            ch == L'?' || ch == L'"' || ch == L'<' || ch == L'>' ||
            ch == L'|' || ch < 32) {
            clean.push_back(L'_');
        }
        else {
            clean.push_back(ch);
        }
    }
    if (clean.empty()) {
        clean = L"extracted_file";
    }
    if (clean.size() > 120) {
        size_t dotPos = clean.find_last_of(L'.');
        std::wstring ext;
        if (dotPos != std::wstring::npos && clean.size() - dotPos <= 15) {
            ext = clean.substr(dotPos);
        }
        clean = clean.substr(0, 100) + ext;
    }
    return clean;
}

void OpenSelectedItem() {
    uint64_t id = GetSelectedEntryId();
    FsEntry* entry = FindEntryById(id);
    if (!entry) {
        return;
    }

    if (entry->isFolder) {
        g_currentFolderId = entry->id;
        RefreshListView();
        return;
    }

    std::vector<uint8_t> rawData;
    if (entry->encrypted) {
        rawData = DecryptAndDecompress(entry->data, entry->originalSize);
    }
    else {
        rawData = entry->data;
    }

    wchar_t tempDir[MAX_PATH] = { 0 };
    GetTempPathW(MAX_PATH, tempDir);
    std::wstring safeName = SanitizeForTempWindowsFile(entry->name);
    std::wstring outPath = std::wstring(tempDir) + L"SergeyFS_" + std::to_wstring(entry->id) + L"_" + safeName;

    std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        MessageBoxW(
            g_hMainWnd,
            L"Не удалось создать временный файл для открытия.",
            L"SergeyFS",
            MB_ICONERROR
        );
        return;
    }
    if (!rawData.empty()) {
        out.write(reinterpret_cast<const char*>(rawData.data()), rawData.size());
    }
    out.close();

    ShellExecuteW(
        g_hMainWnd,
        L"open",
        outPath.c_str(),
        nullptr,
        nullptr,
        SW_SHOWNORMAL
    );
}

bool ImportSingleFileToParent(const std::wstring& diskPath, uint64_t targetParentId, bool doEncrypt, const std::wstring& customName) {
    std::ifstream in(diskPath, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        return false;
    }

    std::streamsize size = in.tellg();
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> raw(static_cast<size_t>(std::max<std::streamsize>(0, size)));
    if (!raw.empty()) {
        in.read(reinterpret_cast<char*>(raw.data()), size);
    }
    in.close();

    std::wstring entryName = customName;
    if (entryName.empty()) {
        size_t pos = diskPath.find_last_of(L"\\/");
        if (pos != std::wstring::npos) {
            entryName = diskPath.substr(pos + 1);
        }
        else {
            entryName = diskPath;
        }
    }

    FsEntry fileEntry;
    fileEntry.id = g_nextId++;
    fileEntry.parentId = targetParentId;
    fileEntry.isFolder = false;
    fileEntry.encrypted = doEncrypt;
    fileEntry.originalSize = raw.size();
    fileEntry.name = entryName;
    if (doEncrypt) {
        fileEntry.data = CompressAndEncrypt(raw);
    }
    else {
        fileEntry.data = std::move(raw);
    }

    g_entries.push_back(std::move(fileEntry));
    return true;
}

void ImportPathRecursive(const std::wstring& diskPath, uint64_t targetParentId, bool doEncrypt) {
    DWORD attrs = GetFileAttributesW(diskPath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        return;
    }

    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        ImportSingleFileToParent(diskPath, targetParentId, doEncrypt, L"");
        return;
    }

    size_t pos = diskPath.find_last_of(L"\\/");
    std::wstring folderName = (pos != std::wstring::npos) ? diskPath.substr(pos + 1) : diskPath;
    if (folderName.empty()) {
        folderName = L"Папка";
    }

    uint64_t newFolderId = g_nextId++;
    FsEntry folder;
    folder.id = newFolderId;
    folder.parentId = targetParentId;
    folder.isFolder = true;
    folder.encrypted = false;
    folder.originalSize = 0;
    folder.name = folderName;
    g_entries.push_back(std::move(folder));

    std::wstring searchMask = diskPath + L"\\*";
    WIN32_FIND_DATAW fd = { 0 };
    HANDLE hFind = FindFirstFileW(searchMask.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        return;
    }

    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
            continue;
        }
        std::wstring childPath = diskPath + L"\\" + fd.cFileName;
        ImportPathRecursive(childPath, newFolderId, doEncrypt);
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
}

void HandleDroppedFiles(HDROP hDrop) {
    UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
    if (count == 0) {
        DragFinish(hDrop);
        return;
    }

    PushUndoSnapshot();
    bool doEncrypt = (SendMessageW(g_hChkEncrypt, BM_GETCHECK, 0, 0) == BST_CHECKED);

    for (UINT i = 0; i < count; ++i) {
        UINT len = DragQueryFileW(hDrop, i, nullptr, 0);
        if (len > 0) {
            std::wstring path(static_cast<size_t>(len) + 1, L'\0');
            DragQueryFileW(hDrop, i, &path[0], len + 1);
            path.resize(static_cast<size_t>(len));
            ImportPathRecursive(path, g_currentFolderId, doEncrypt);
        }
    }

    DragFinish(hDrop);
    SaveFileSystem(g_fsFilePath);
    RefreshListView();
}
void CreateNewFolder() {
    std::wstring name = L"Новая папка";
    if (!ShowUnlimitedNameDialog(g_hMainWnd, L"Создание папки", name)) {
        return;
    }

    PushUndoSnapshot();

    FsEntry folder;
    folder.id = g_nextId++;
    folder.parentId = g_currentFolderId;
    folder.isFolder = true;
    folder.encrypted = false;
    folder.originalSize = 0;
    folder.name = name;

    g_entries.push_back(std::move(folder));
    SaveFileSystem(g_fsFilePath);
    RefreshListView();
}

void AddFileFromDisk() {
    std::vector<wchar_t> fileBuf(4096, L'\0');
    OPENFILENAMEW ofn = { sizeof(ofn) };
    ofn.hwndOwner = g_hMainWnd;
    ofn.lpstrFilter = L"Все файлы (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf.data();
    ofn.nMaxFile = static_cast<DWORD>(fileBuf.size());
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;

    if (!GetOpenFileNameW(&ofn)) {
        return;
    }

    std::wstring srcPath(fileBuf.data());
    size_t pos = srcPath.find_last_of(L"\\/");
    std::wstring defaultName;
    if (pos != std::wstring::npos) {
        defaultName = srcPath.substr(pos + 1);
    }
    else {
        defaultName = srcPath;
    }

    if (!ShowUnlimitedNameDialog(g_hMainWnd, L"Имя файла в SergeyFS", defaultName)) {
        return;
    }

    PushUndoSnapshot();
    bool doEncrypt = (SendMessageW(g_hChkEncrypt, BM_GETCHECK, 0, 0) == BST_CHECKED);

    if (!ImportSingleFileToParent(srcPath, g_currentFolderId, doEncrypt, defaultName)) {
        MessageBoxW(
            g_hMainWnd,
            L"Не удалось прочитать выбранный файл.",
            L"SergeyFS",
            MB_ICONERROR
        );
        return;
    }

    SaveFileSystem(g_fsFilePath);
    RefreshListView();
}

void RenameSelectedItem() {
    uint64_t id = GetSelectedEntryId();
    FsEntry* entry = FindEntryById(id);
    if (!entry) {
        return;
    }

    std::wstring newName = entry->name;
    if (!ShowUnlimitedNameDialog(g_hMainWnd, L"Переименовать", newName)) {
        return;
    }

    PushUndoSnapshot();

    entry->name = newName;
    SaveFileSystem(g_fsFilePath);
    RefreshListView();
}

void DeleteSelectedItem() {
    uint64_t id = GetSelectedEntryId();
    FsEntry* entry = FindEntryById(id);
    if (!entry) {
        return;
    }

    int res = MessageBoxW(
        g_hMainWnd,
        L"Удалить выбранный элемент?",
        L"SergeyFS",
        MB_YESNO | MB_ICONQUESTION
    );
    if (res == IDYES) {
        PushUndoSnapshot();
        DeleteEntryRecursive(id);
        SaveFileSystem(g_fsFilePath);
        RefreshListView();
    }
}

void NavigateUp() {
    if (g_currentFolderId == 0) {
        return;
    }
    FsEntry* cur = FindEntryById(g_currentFolderId);
    if (cur) {
        g_currentFolderId = cur->parentId;
    }
    else {
        g_currentFolderId = 0;
    }
    RefreshListView();
}

void CloneFileSystemToAnotherFolder() {
    SaveFileSystem(g_fsFilePath);

    BROWSEINFOW bi = { 0 };
    bi.hwndOwner = g_hMainWnd;
    bi.lpszTitle = L"Выберите папку для сохранения клона SergeyFS.fs";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;

    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) {
        return;
    }

    wchar_t folderPath[MAX_PATH] = { 0 };
    if (SHGetPathFromIDListW(pidl, folderPath)) {
        std::wstring dest = std::wstring(folderPath) + L"\\SergeyFS_Clone.fs";
        if (CopyFileW(g_fsFilePath.c_str(), dest.c_str(), FALSE)) {
            std::wstring msg = L"Клон успешно создан:\n" + dest;
            MessageBoxW(
                g_hMainWnd,
                msg.c_str(),
                L"SergeyFS",
                MB_ICONINFORMATION
            );
        }
        else {
            MessageBoxW(
                g_hMainWnd,
                L"Ошибка при копировании файла .fs.",
                L"SergeyFS",
                MB_ICONERROR
            );
        }
    }
    CoTaskMemFree(pidl);
}
bool GenerateSelfExtractingBat(const std::wstring& batOutPath) {
    std::ifstream in(g_exeFilePath, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        return false;
    }

    std::streamsize size = in.tellg();
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> exeBytes(static_cast<size_t>(std::max<std::streamsize>(0, size)));
    if (!exeBytes.empty()) {
        in.read(reinterpret_cast<char*>(exeBytes.data()), size);
    }
    in.close();

    std::ofstream out(batOutPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }

    std::string header;
    header += "@echo off\r\n";
    header += "cd /d \"%~dp0\"\r\n";
    header += "set \"HEXFILE=%TEMP%\\sergeyfs_dump_%RANDOM%.hex\"\r\n";
    header += "set \"OUTEXE=%~dp0SergeyFS_Clone.exe\"\r\n";
    header += "findstr /B \"HEX:\" \"%~f0\" > \"%HEXFILE%\"\r\n";
    header += "powershell -NoProfile -Command \"(Get-Content '%HEXFILE%') -replace '^HEX:', '' | Set-Content '%HEXFILE%'\"\r\n";
    header += "certutil -f -decodehex \"%HEXFILE%\" \"%OUTEXE%\" >nul\r\n";
    header += "del /f /q \"%HEXFILE%\" >nul 2>&1\r\n";
    header += "echo EXE clone successfully created: %OUTEXE%\r\n";
    header += "choice /C YN /M \"Run SergeyFS_Clone.exe now?\"\r\n";
    header += "if errorlevel 2 goto :eof\r\n";
    header += "if errorlevel 1 start \"\" \"%OUTEXE%\"\r\n";
    header += "goto :eof\r\n";

    out.write(header.data(), header.size());

    const char* hexChars = "0123456789ABCDEF";
    std::string line;
    line.reserve(128);

    for (size_t i = 0; i < exeBytes.size(); i += 32) {
        line = "HEX:";
        size_t chunkEnd = std::min(exeBytes.size(), i + 32);
        for (size_t j = i; j < chunkEnd; ++j) {
            uint8_t b = exeBytes[j];
            line.push_back(hexChars[(b >> 4) & 0x0F]);
            line.push_back(hexChars[b & 0x0F]);
        }
        line += "\r\n";
        out.write(line.data(), line.size());
    }

    return out.good();
}

void CreateBatCloneFlow() {
    ShellExecuteW(
        g_hMainWnd,
        L"runas",
        L"cmd.exe",
        L"/c echo SergeyFS Admin Check",
        nullptr,
        SW_HIDE
    );

    wchar_t saveBuf[MAX_PATH] = L"SergeyFS_Clone.bat";
    OPENFILENAMEW ofn = { sizeof(ofn) };
    ofn.hwndOwner = g_hMainWnd;
    ofn.lpstrFilter = L"Пакетный файл (*.bat)\0*.bat\0";
    ofn.lpstrFile = saveBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"bat";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    if (!GetSaveFileNameW(&ofn)) {
        return;
    }

    if (GenerateSelfExtractingBat(saveBuf)) {
        MessageBoxW(
            g_hMainWnd,
            L"Успех! .bat клон исполняемого файла успешно сохранён.",
            L"SergeyFS",
            MB_ICONINFORMATION
        );
    }
    else {
        MessageBoxW(
            g_hMainWnd,
            L"Не удалось создать .bat файл.",
            L"SergeyFS",
            MB_ICONERROR
        );
    }
}

void LayoutControls(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    int pad = 10;
    int btnH = 30;
    int topY = pad;

    MoveWindow(g_hPathEdit, pad, topY, w - pad * 2, 26, TRUE);
    topY += 34;

    int x = pad;
    MoveWindow(GetDlgItem(hwnd, ID_BTN_UP), x, topY, 85, btnH, TRUE);
    x += 91;
    MoveWindow(GetDlgItem(hwnd, ID_BTN_NEW_FOLDER), x, topY, 110, btnH, TRUE);
    x += 116;
    MoveWindow(GetDlgItem(hwnd, ID_BTN_ADD_FILE), x, topY, 125, btnH, TRUE);
    x += 131;
    MoveWindow(GetDlgItem(hwnd, ID_BTN_OPEN), x, topY, 85, btnH, TRUE);
    x += 91;
    MoveWindow(GetDlgItem(hwnd, ID_BTN_RENAME), x, topY, 115, btnH, TRUE);
    x += 121;
    MoveWindow(GetDlgItem(hwnd, ID_BTN_DELETE), x, topY, 85, btnH, TRUE);

    topY += btnH + 8;
    x = pad;
    MoveWindow(g_hChkEncrypt, x, topY, 270, 26, TRUE);
    x += 276;
    MoveWindow(GetDlgItem(hwnd, ID_BTN_CLONE_FS), x, topY, 175, 28, TRUE);
    x += 181;
    MoveWindow(GetDlgItem(hwnd, ID_BTN_CLONE_BAT), x, topY, 215, 28, TRUE);

    topY += 36;
    int listH = std::max(100, h - topY - pad);
    MoveWindow(g_hListView, pad, topY, w - pad * 2, listH, TRUE);
}

void AddToolbarButton(HWND hwnd, int id, const wchar_t* text) {
    HWND b = CreateWindowExW(
        0,
        L"BUTTON",
        text,
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 100, 30,
        hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        g_hInst,
        nullptr
    );
    SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(g_hFontUI), TRUE);
}
void SaveCurrentStateOnExit(HWND hwnd) {
    HiddenSettings cfg = LoadHiddenSettings();
    cfg.magic = 0x53465331;

    WINDOWPLACEMENT wp = { sizeof(wp) };
    if (GetWindowPlacement(hwnd, &wp)) {
        cfg.maximized = (wp.showCmd == SW_SHOWMAXIMIZED) ? 1 : 0;
        cfg.winX = wp.rcNormalPosition.left;
        cfg.winY = wp.rcNormalPosition.top;
        cfg.winW = wp.rcNormalPosition.right - wp.rcNormalPosition.left;
        cfg.winH = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
    }

    cfg.encryptChecked = (SendMessageW(g_hChkEncrypt, BM_GETCHECK, 0, 0) == BST_CHECKED) ? 1 : 0;
    cfg.col0Width = ListView_GetColumnWidth(g_hListView, 0);
    cfg.col1Width = ListView_GetColumnWidth(g_hListView, 1);
    cfg.col2Width = ListView_GetColumnWidth(g_hListView, 2);

    SaveHiddenSettings(cfg);
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        HiddenSettings* initCfg = reinterpret_cast<HiddenSettings*>(cs->lpCreateParams);

        DragAcceptFiles(hwnd, TRUE);

        g_hFontUI = CreateFontW(
            -15, 0, 0, 0,
            FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE,
            L"Segoe UI"
        );

        g_hPathEdit = CreateWindowExW(
            WS_EX_CLIENTEDGE,
            L"EDIT",
            L"SergeyFS:\\",
            WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL,
            0, 0, 100, 26,
            hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_EDIT_PATH)),
            g_hInst,
            nullptr
        );

        AddToolbarButton(hwnd, ID_BTN_UP, L"Назад");
        AddToolbarButton(hwnd, ID_BTN_NEW_FOLDER, L"Новая папка");
        AddToolbarButton(hwnd, ID_BTN_ADD_FILE, L"Добавить файл");
        AddToolbarButton(hwnd, ID_BTN_OPEN, L"Открыть");
        AddToolbarButton(hwnd, ID_BTN_RENAME, L"Переименовать");
        AddToolbarButton(hwnd, ID_BTN_DELETE, L"Удалить");

        g_hChkEncrypt = CreateWindowExW(
            0,
            L"BUTTON",
            L"Шифровать и сжать (до 1 байта)",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            0, 0, 260, 26,
            hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_CHK_ENCRYPT)),
            g_hInst,
            nullptr
        );
        SendMessageW(
            g_hChkEncrypt,
            BM_SETCHECK,
            (initCfg && initCfg->encryptChecked) ? BST_CHECKED : BST_UNCHECKED,
            0
        );

        AddToolbarButton(hwnd, ID_BTN_CLONE_FS, L"Клон .fs в другую папку");
        AddToolbarButton(hwnd, ID_BTN_CLONE_BAT, L"Создать .bat файла клона exe");

        g_hListView = CreateWindowExW(
            WS_EX_CLIENTEDGE,
            WC_LISTVIEWW,
            L"",
            WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
            0, 0, 400, 300,
            hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_LISTVIEW)),
            g_hInst,
            nullptr
        );
        ListView_SetExtendedListViewStyle(g_hListView, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

        SendMessageW(g_hPathEdit, WM_SETFONT, reinterpret_cast<WPARAM>(g_hFontUI), TRUE);
        SendMessageW(g_hChkEncrypt, WM_SETFONT, reinterpret_cast<WPARAM>(g_hFontUI), TRUE);
        SendMessageW(g_hListView, WM_SETFONT, reinterpret_cast<WPARAM>(g_hFontUI), TRUE);

        LVCOLUMNW col = { 0 };
        col.mask = LVCF_TEXT | LVCF_WIDTH;

        col.pszText = const_cast<LPWSTR>(L"Имя (любая длина и символы)");
        col.cx = initCfg ? initCfg->col0Width : 460;
        ListView_InsertColumn(g_hListView, 0, &col);

        col.pszText = const_cast<LPWSTR>(L"Тип");
        col.cx = initCfg ? initCfg->col1Width : 160;
        ListView_InsertColumn(g_hListView, 1, &col);

        col.pszText = const_cast<LPWSTR>(L"Размер в контейнере");
        col.cx = initCfg ? initCfg->col2Width : 220;
        ListView_InsertColumn(g_hListView, 2, &col);

        RefreshListView();
        return 0;
    }
    case WM_DROPFILES: {
        HandleDroppedFiles(reinterpret_cast<HDROP>(wParam));
        return 0;
    }
    case WM_SIZE: {
        LayoutControls(hwnd);
        return 0;
    }
    case WM_COMMAND: {
        switch (LOWORD(wParam)) {
        case ID_BTN_UP:
            NavigateUp();
            break;
        case ID_BTN_NEW_FOLDER:
            CreateNewFolder();
            break;
        case ID_BTN_ADD_FILE:
            AddFileFromDisk();
            break;
        case ID_BTN_OPEN:
            OpenSelectedItem();
            break;
        case ID_BTN_RENAME:
            RenameSelectedItem();
            break;
        case ID_BTN_DELETE:
            DeleteSelectedItem();
            break;
        case ID_BTN_CLONE_FS:
            CloneFileSystemToAnotherFolder();
            break;
        case ID_BTN_CLONE_BAT:
            CreateBatCloneFlow();
            break;
        }
        return 0;
    }
    case WM_NOTIFY: {
        LPNMHDR nm = reinterpret_cast<LPNMHDR>(lParam);
        if (nm->idFrom == ID_LISTVIEW && nm->code == NM_DBLCLK) {
            OpenSelectedItem();
        }
        return 0;
    }
    case WM_DESTROY: {
        SaveCurrentStateOnExit(hwnd);
        SaveFileSystem(g_fsFilePath);
        if (g_hFontUI) {
            DeleteObject(g_hFontUI);
        }
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    g_hInst = hInstance;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_LISTVIEW_CLASSES };
    InitCommonControlsEx(&icc);

    std::wstring exeDir = GetExeDirectory();
    g_fsFilePath = exeDir + L"\\SergeyFS.fs";
    LoadFileSystem(g_fsFilePath);

    HiddenSettings cfg = LoadHiddenSettings();

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_WINDOW + 1));
    wc.lpszClassName = L"SergeyFSMainWindowClass";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
    wc.hIconSm = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
    RegisterClassExW(&wc);

    g_hMainWnd = CreateWindowExW(
        0,
        L"SergeyFSMainWindowClass",
        L"SergeyFS — Файловый менеджер",
        WS_OVERLAPPEDWINDOW,
        cfg.winX, cfg.winY, cfg.winW, cfg.winH,
        nullptr,
        nullptr,
        hInstance,
        &cfg
    );

    if (cfg.maximized) {
        ShowWindow(g_hMainWnd, SW_SHOWMAXIMIZED);
    }
    else {
        ShowWindow(g_hMainWnd, nCmdShow);
    }
    UpdateWindow(g_hMainWnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN) {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (ctrl && msg.wParam == 'Z') {
                if (shift) {
                    PerformRedo();
                }
                else {
                    PerformUndo();
                }
                continue;
            }
            if (ctrl && msg.wParam == 'Y') {
                PerformRedo();
                continue;
            }
            if (ctrl && msg.wParam == 'N') {
                CreateNewFolder();
                continue;
            }
            if (ctrl && msg.wParam == 'O') {
                AddFileFromDisk();
                continue;
            }
            if (msg.wParam == VK_DELETE) {
                DeleteSelectedItem();
                continue;
            }
            if (msg.wParam == VK_F2) {
                RenameSelectedItem();
                continue;
            }
            if (msg.wParam == VK_RETURN && GetFocus() == g_hListView) {
                OpenSelectedItem();
                continue;
            }
            if (msg.wParam == VK_BACK && GetFocus() == g_hListView) {
                NavigateUp();
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    CoUninitialize();
    return static_cast<int>(msg.wParam);
}
