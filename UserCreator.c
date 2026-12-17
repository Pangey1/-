#include <windows.h>
#include <commdlg.h>

#define ID_LIST_USERS 101
#define ID_EDIT_NAME 102
#define ID_EDIT_PASS 103
#define ID_CHK_ADMIN 104
#define ID_BTN_CREATE 105
#define ID_BTN_CONFIRM 106
#define ID_BTN_DELETE 107
#define ID_BTN_AVATAR 108
#define ID_BTN_SWITCH 109
#define ID_BTN_REFRESH 110

typedef BOOL (WINAPI *pConvertSidToStringSidW)(PSID, LPWSTR *);

HWND g_hList = NULL;
HWND g_hLblName = NULL;
HWND g_hEditName = NULL;
HWND g_hLblPass = NULL;
HWND g_hEditPass = NULL;
HWND g_hChkAdmin = NULL;
HWND g_hBtnCreate = NULL;
HWND g_hBtnConfirm = NULL;
HWND g_hBtnDelete = NULL;
HWND g_hBtnAvatar = NULL;
HWND g_hBtnSwitch = NULL;
HWND g_hBtnRefresh = NULL;

int HasForbiddenChars(const WCHAR *str) {
    int i;
    if (!str) {
        return 1;
    }
    for (i = 0; str[i] != 0; i++) {
        if (str[i] == L'"' || str[i] == L'&' || str[i] == L'|' || str[i] == L'>' || str[i] == L'<' || str[i] == L'^') {
            return 1;
        }
    }
    return 0;
}

DWORD RunCmdHidden(const WCHAR *commandArgs) {
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    WCHAR cmdLine[1024];
    DWORD exitCode;

    if (!commandArgs || lstrlenW(commandArgs) >= 980) {
        return 1;
    }

    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    ZeroMemory(&pi, sizeof(pi));

    lstrcpyW(cmdLine, L"cmd.exe /c ");
    lstrcatW(cmdLine, commandArgs);

    if (!CreateProcessW(NULL, cmdLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        return 1;
    }

    WaitForSingleObject(pi.hProcess, 10000);
    exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return exitCode;
}

void GetAdminsGroupName(WCHAR *outName, DWORD maxLen) {
    SID_IDENTIFIER_AUTHORITY ntAuth = SECURITY_NT_AUTHORITY;
    PSID pAdminSid;
    WCHAR domainName[256];
    DWORD groupLen;
    DWORD domainLen;
    SID_NAME_USE snu;

    lstrcpyW(outName, L"Administrators");
    pAdminSid = NULL;

    if (!AllocateAndInitializeSid(&ntAuth, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &pAdminSid)) {
        return;
    }

    groupLen = maxLen - 1;
    domainLen = 255;
    LookupAccountSidW(NULL, pAdminSid, outName, &groupLen, domainName, &domainLen, &snu);
    FreeSid(pAdminSid);
}

int GetUserSidString(const WCHAR *userName, WCHAR *outSid, DWORD maxSidLen) {
    HMODULE hAdvapi;
    pConvertSidToStringSidW fnConvertSid;
    BYTE sidBuf[256];
    DWORD sidSize;
    WCHAR domainName[256];
    DWORD domainSize;
    SID_NAME_USE snu;
    WCHAR *strSid;

    hAdvapi = GetModuleHandleW(L"advapi32.dll");
    if (!hAdvapi) {
        hAdvapi = LoadLibraryW(L"advapi32.dll");
    }
    if (!hAdvapi) {
        return 0;
    }

    fnConvertSid = (pConvertSidToStringSidW)GetProcAddress(hAdvapi, "ConvertSidToStringSidW");
    if (!fnConvertSid) {
        return 0;
    }

    sidSize = sizeof(sidBuf);
    domainSize = 255;
    if (!LookupAccountNameW(NULL, userName, (PSID)sidBuf, &sidSize, domainName, &domainSize, &snu)) {
        return 0;
    }

    strSid = NULL;
    if (!fnConvertSid((PSID)sidBuf, &strSid)) {
        return 0;
    }

    if ((DWORD)lstrlenW(strSid) >= maxSidLen) {
        LocalFree(strSid);
        return 0;
    }

    lstrcpyW(outSid, strSid);
    LocalFree(strSid);
    return 1;
}
void RefreshUserList(void) {
    HANDLE hRead;
    HANDLE hWrite;
    SECURITY_ATTRIBUTES sa;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    WCHAR cmd[256];
    char oemBuf[16384];
    WCHAR wBuf[16384];
    DWORD totalRead;
    DWORD bytesRead;
    int wLen;
    int i;
    int lineStart;
    WCHAR *line;
    int k;

    if (!g_hList) {
        return;
    }

    SendMessageW(g_hList, LB_RESETCONTENT, 0, 0);

    ZeroMemory(&sa, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = NULL;

    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        return;
    }

    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    ZeroMemory(&pi, sizeof(pi));

    lstrcpyW(cmd, L"cmd.exe /c wmic useraccount where \"LocalAccount=True\" get name");

    if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(hWrite);
        CloseHandle(hRead);
        return;
    }

    CloseHandle(hWrite);

    totalRead = 0;
    while (totalRead < sizeof(oemBuf) - 2) {
        if (!ReadFile(hRead, oemBuf + totalRead, sizeof(oemBuf) - 2 - totalRead, &bytesRead, NULL) || bytesRead == 0) {
            break;
        }
        totalRead += bytesRead;
    }

    WaitForSingleObject(pi.hProcess, 6000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hRead);

    if (totalRead == 0) {
        return;
    }

    oemBuf[totalRead] = 0;
    wLen = MultiByteToWideChar(CP_OEMCP, 0, oemBuf, (int)totalRead, wBuf, 16380);
    if (wLen <= 0) {
        return;
    }
    wBuf[wLen] = 0;

    lineStart = 0;
    for (i = 0; i <= wLen; i++) {
        if (wBuf[i] == L'\r' || wBuf[i] == L'\n' || wBuf[i] == 0) {
            if (i > lineStart) {
                wBuf[i] = 0;
                line = wBuf + lineStart;
                k = lstrlenW(line);
                while (k > 0 && (line[k - 1] == L' ' || line[k - 1] == L'\t')) {
                    k--;
                }
                line[k] = 0;
                while (*line == L' ' || *line == L'\t') {
                    line++;
                }
                if (lstrlenW(line) > 0 && lstrcmpiW(line, L"Name") != 0) {
                    SendMessageW(g_hList, LB_ADDSTRING, 0, (LPARAM)line);
                }
            }
            lineStart = i + 1;
        }
    }
}
void HandleCreateUser(HWND hwnd) {
    WCHAR userName[256];
    WCHAR password[256];
    WCHAR cmd[800];
    WCHAR adminGroup[256];

    ZeroMemory(userName, sizeof(userName));
    ZeroMemory(password, sizeof(password));
    GetWindowTextW(g_hEditName, userName, 255);
    GetWindowTextW(g_hEditPass, password, 255);

    if (lstrlenW(userName) == 0) {
        MessageBoxW(hwnd, L"Введите имя нового пользователя!", L"Ошибка", MB_OK | MB_ICONWARNING);
        return;
    }

    if (HasForbiddenChars(userName) || HasForbiddenChars(password)) {
        MessageBoxW(hwnd, L"Имя или пароль содержат недопустимые символы командной строки.", L"Ошибка", MB_OK | MB_ICONWARNING);
        return;
    }

    lstrcpyW(cmd, L"net user \"");
    lstrcatW(cmd, userName);
    lstrcatW(cmd, L"\" \"");
    lstrcatW(cmd, password);
    lstrcatW(cmd, L"\" /add");

    if (RunCmdHidden(cmd) == 0) {
        if (SendMessageW(g_hChkAdmin, BM_GETCHECK, 0, 0) == BST_CHECKED) {
            GetAdminsGroupName(adminGroup, 256);
            lstrcpyW(cmd, L"net localgroup \"");
            lstrcatW(cmd, adminGroup);
            lstrcatW(cmd, L"\" \"");
            lstrcatW(cmd, userName);
            lstrcatW(cmd, L"\" /add");
            RunCmdHidden(cmd);
        }
        RefreshUserList();
        MessageBoxW(hwnd, L"Успех! Пользователь создан.", L"Успех", MB_OK | MB_ICONINFORMATION);
    } else {
        MessageBoxW(hwnd, L"Ошибка при создании пользователя. Проверьте права администратора и сложность пароля.", L"Ошибка", MB_OK | MB_ICONERROR);
    }
}

void HandleConfirmModify(HWND hwnd) {
    int sel;
    WCHAR oldName[256];
    WCHAR newName[256];
    WCHAR newPass[256];
    WCHAR prompt[400];
    WCHAR cmd[800];
    WCHAR adminGroup[256];
    int ok;
    int changed;

    sel = (int)SendMessageW(g_hList, LB_GETCURSEL, 0, 0);
    if (sel == LB_ERR) {
        MessageBoxW(hwnd, L"Выберите пользователя из списка!", L"Внимание", MB_OK | MB_ICONWARNING);
        return;
    }

    ZeroMemory(oldName, sizeof(oldName));
    if (SendMessageW(g_hList, LB_GETTEXTLEN, (WPARAM)sel, 0) >= 255) {
        return;
    }
    SendMessageW(g_hList, LB_GETTEXT, (WPARAM)sel, (LPARAM)oldName);

    ZeroMemory(newName, sizeof(newName));
    ZeroMemory(newPass, sizeof(newPass));
    GetWindowTextW(g_hEditName, newName, 255);
    GetWindowTextW(g_hEditPass, newPass, 255);

    if (HasForbiddenChars(newName) || HasForbiddenChars(newPass)) {
        MessageBoxW(hwnd, L"Недопустимые символы в имени или пароле.", L"Ошибка", MB_OK | MB_ICONWARNING);
        return;
    }

    lstrcpyW(prompt, L"Вы подтверждаете принятие изменений для профиля:\n");
    lstrcatW(prompt, oldName);
    lstrcatW(prompt, L"?");

    if (MessageBoxW(hwnd, prompt, L"Подтверждение изменений", MB_YESNO | MB_ICONQUESTION) != IDYES) {
        return;
    }

    ok = 1;
    changed = 0;

    if (lstrlenW(newPass) > 0) {
        lstrcpyW(cmd, L"net user \"");
        lstrcatW(cmd, oldName);
        lstrcatW(cmd, L"\" \"");
        lstrcatW(cmd, newPass);
        lstrcatW(cmd, L"\"");
        if (RunCmdHidden(cmd) == 0) {
            changed = 1;
        } else {
            ok = 0;
        }
    }

    if (ok && lstrlenW(newName) > 0 && lstrcmpW(oldName, newName) != 0) {
        lstrcpyW(cmd, L"wmic useraccount where name='");
        lstrcatW(cmd, oldName);
        lstrcatW(cmd, L"' rename '");
        lstrcatW(cmd, newName);
        lstrcatW(cmd, L"'");
        if (RunCmdHidden(cmd) == 0) {
            lstrcpyW(oldName, newName);
            changed = 1;
        } else {
            ok = 0;
        }
    }

    if (ok && SendMessageW(g_hChkAdmin, BM_GETCHECK, 0, 0) == BST_CHECKED) {
        GetAdminsGroupName(adminGroup, 256);
        lstrcpyW(cmd, L"net localgroup \"");
        lstrcatW(cmd, adminGroup);
        lstrcatW(cmd, L"\" \"");
        lstrcatW(cmd, oldName);
        lstrcatW(cmd, L"\" /add");
        RunCmdHidden(cmd);
        changed = 1;
    }

    if (ok && changed) {
        RefreshUserList();
        MessageBoxW(hwnd, L"Успех! Изменения приняты и применены.", L"Успех", MB_OK | MB_ICONINFORMATION);
    } else if (!changed && ok) {
        MessageBoxW(hwnd, L"Укажите новое имя, пароль или галочку администратора.", L"Внимание", MB_OK | MB_ICONINFORMATION);
    } else {
        MessageBoxW(hwnd, L"Ошибка при применении изменений.", L"Ошибка", MB_OK | MB_ICONERROR);
    }
}

void HandleDeleteUser(HWND hwnd) {
    int sel;
    WCHAR userName[256];
    WCHAR prompt[340];
    WCHAR cmd[600];

    sel = (int)SendMessageW(g_hList, LB_GETCURSEL, 0, 0);
    if (sel == LB_ERR) {
        MessageBoxW(hwnd, L"Выберите пользователя для удаления!", L"Внимание", MB_OK | MB_ICONWARNING);
        return;
    }

    ZeroMemory(userName, sizeof(userName));
    if (SendMessageW(g_hList, LB_GETTEXTLEN, (WPARAM)sel, 0) >= 255) {
        return;
    }
    SendMessageW(g_hList, LB_GETTEXT, (WPARAM)sel, (LPARAM)userName);

    lstrcpyW(prompt, L"Вы действительно хотите удалить пользователя:\n");
    lstrcatW(prompt, userName);
    lstrcatW(prompt, L"?");

    if (MessageBoxW(hwnd, prompt, L"Подтверждение удаления", MB_YESNO | MB_ICONWARNING) != IDYES) {
        return;
    }

    lstrcpyW(cmd, L"net user \"");
    lstrcatW(cmd, userName);
    lstrcatW(cmd, L"\" /delete");

    if (RunCmdHidden(cmd) == 0) {
        SetWindowTextW(g_hEditName, L"");
        SetWindowTextW(g_hEditPass, L"");
        RefreshUserList();
        MessageBoxW(hwnd, L"Успех! Пользователь удалён.", L"Успех", MB_OK | MB_ICONINFORMATION);
    } else {
        MessageBoxW(hwnd, L"Не удалось удалить пользователя.", L"Ошибка", MB_OK | MB_ICONERROR);
    }
}

void HandleSetAvatar(HWND hwnd) {
    WCHAR userName[256];
    WCHAR sidStr[256];
    WCHAR srcFile[MAX_PATH];
    WCHAR destDir[MAX_PATH];
    WCHAR destFile[MAX_PATH];
    WCHAR regPath[512];
    OPENFILENAMEW ofn;
    HKEY hKey;
    const WCHAR *ext;
    int len;
    DWORD sizes[6];
    WCHAR valName[32];
    int i;

    ZeroMemory(userName, sizeof(userName));
    GetWindowTextW(g_hEditName, userName, 255);

    if (lstrlenW(userName) == 0) {
        MessageBoxW(hwnd, L"Выберите пользователя в списке или введите его имя!", L"Внимание", MB_OK | MB_ICONWARNING);
        return;
    }

    if (!GetUserSidString(userName, sidStr, 255)) {
        MessageBoxW(hwnd, L"Не удалось найти SID пользователя. Сначала создайте его!", L"Ошибка", MB_OK | MB_ICONERROR);
        return;
    }

    ZeroMemory(srcFile, sizeof(srcFile));
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"Images (*.jpg;*.png;*.bmp)\0*.jpg;*.jpeg;*.png;*.bmp\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = srcFile;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;

    if (!GetOpenFileNameW(&ofn)) {
        return;
    }

    lstrcpyW(destDir, L"C:\\ProgramData\\Microsoft\\User Account Pictures\\");
    lstrcatW(destDir, sidStr);
    CreateDirectoryW(destDir, NULL);

    ext = L".jpg";
    len = lstrlenW(srcFile);
    if (len > 4) {
        if (lstrcmpiW(srcFile + len - 4, L".png") == 0) ext = L".png";
        else if (lstrcmpiW(srcFile + len - 4, L".bmp") == 0) ext = L".bmp";
    }

    lstrcpyW(destFile, destDir);
    lstrcatW(destFile, L"\\avatar");
    lstrcatW(destFile, ext);

    if (!CopyFileW(srcFile, destFile, FALSE)) {
        MessageBoxW(hwnd, L"Не удалось скопировать картинку. Запустите программу от имени администратора.", L"Ошибка", MB_OK | MB_ICONERROR);
        return;
    }

    lstrcpyW(regPath, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AccountPicture\\Users\\");
    lstrcatW(regPath, sidStr);

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, regPath, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS) {
        sizes[0] = 32;
        sizes[1] = 40;
        sizes[2] = 48;
        sizes[3] = 96;
        sizes[4] = 192;
        sizes[5] = 240;

        for (i = 0; i < 6; i++) {
            wsprintfW(valName, L"Image%u", sizes[i]);
            RegSetValueExW(hKey, valName, 0, REG_SZ, (const BYTE *)destFile, (DWORD)((lstrlenW(destFile) + 1) * sizeof(WCHAR)));
        }
        RegCloseKey(hKey);
        MessageBoxW(hwnd, L"Успех! Аватар пользователя установлен.", L"Успех", MB_OK | MB_ICONINFORMATION);
    } else {
        MessageBoxW(hwnd, L"Не удалось записать настройки аватара в реестр.", L"Ошибка", MB_OK | MB_ICONERROR);
    }
}

void HandleSwitchProfile(HWND hwnd) {
    WCHAR userName[256];
    WCHAR prompt[360];

    ZeroMemory(userName, sizeof(userName));
    GetWindowTextW(g_hEditName, userName, 255);

    if (lstrlenW(userName) > 0) {
        lstrcpyW(prompt, L"Перейти на экран входа для входа в профиль:\n");
        lstrcatW(prompt, userName);
        lstrcatW(prompt, L"?");
    } else {
        lstrcpyW(prompt, L"Перейти на экран выбора и входа в профиль?");
    }

    if (MessageBoxW(hwnd, prompt, L"Вход в профиль", MB_YESNO | MB_ICONQUESTION) != IDYES) {
        return;
    }

    if (RunCmdHidden(L"tsdiscon.exe") != 0) {
        ExitWindowsEx(EWX_LOGOFF, 0);
    }
}

void LayoutControls(HWND hwnd) {
    RECT rc;
    int w;
    int h;
    int listW;
    int rightX;
    int rightW;

    GetClientRect(hwnd, &rc);
    w = rc.right - rc.left;
    h = rc.bottom - rc.top;

    if (w < 460) w = 460;
    if (h < 390) h = 390;

    listW = (w * 45) / 100;
    rightX = listW + 24;
    rightW = w - rightX - 14;

    MoveWindow(g_hList, 12, 12, listW, h - 56, TRUE);
    MoveWindow(g_hBtnRefresh, 12, h - 38, listW, 26, TRUE);

    MoveWindow(g_hLblName, rightX, 14, rightW, 20, TRUE);
    MoveWindow(g_hEditName, rightX, 36, rightW, 24, TRUE);

    MoveWindow(g_hLblPass, rightX, 70, rightW, 20, TRUE);
    MoveWindow(g_hEditPass, rightX, 92, rightW, 24, TRUE);

    MoveWindow(g_hChkAdmin, rightX, 126, rightW, 24, TRUE);

    MoveWindow(g_hBtnCreate, rightX, 160, rightW, 30, TRUE);
    MoveWindow(g_hBtnConfirm, rightX, 198, rightW, 30, TRUE);
MoveWindow(g_hBtnAvatar, rightX, 236, rightW, 30, TRUE);
MoveWindow(g_hBtnDelete, rightX, 274, rightW, 30, TRUE);
MoveWindow(g_hBtnSwitch, rightX, 316, rightW, 32, TRUE);
}
LRESULT CALLBACK UserWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
int id;
int code;
int sel;
WCHAR selName[256];
if (msg == WM_SIZE) {
LayoutControls(hwnd);
return 0;
} else if (msg == WM_COMMAND) {
id = LOWORD(wParam);
code = HIWORD(wParam);
if (id == ID_LIST_USERS && code == LBN_SELCHANGE) {
sel = (int)SendMessageW(g_hList, LB_GETCURSEL, 0, 0);
if (sel != LB_ERR && SendMessageW(g_hList, LB_GETTEXTLEN, (WPARAM)sel, 0) < 255) {
ZeroMemory(selName, sizeof(selName));
SendMessageW(g_hList, LB_GETTEXT, (WPARAM)sel, (LPARAM)selName);
SetWindowTextW(g_hEditName, selName);
SetWindowTextW(g_hEditPass, L"");
}
return 0;
} else if (id == ID_BTN_CREATE) {
HandleCreateUser(hwnd);
return 0;
} else if (id == ID_BTN_CONFIRM) {
HandleConfirmModify(hwnd);
return 0;
} else if (id == ID_BTN_AVATAR) {
HandleSetAvatar(hwnd);
return 0;
} else if (id == ID_BTN_DELETE) {
HandleDeleteUser(hwnd);
return 0;
} else if (id == ID_BTN_SWITCH) {
HandleSwitchProfile(hwnd);
return 0;
} else if (id == ID_BTN_REFRESH) {
RefreshUserList();
return 0;
}
} else if (msg == WM_DESTROY) {
PostQuitMessage(0);
return 0;
}
return DefWindowProcW(hwnd, msg, wParam, lParam);
}
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
WNDCLASSW wc;
HWND hwnd;
MSG msg;
HFONT hFont;
(void)hPrevInstance;
(void)lpCmdLine;
ZeroMemory(&wc, sizeof(wc));
wc.lpfnWndProc = UserWndProc;
wc.hInstance = hInstance;
wc.hCursor = LoadCursor(NULL, IDC_ARROW);
wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
wc.lpszClassName = L"UserCreatorFullClass";
wc.hIcon = LoadIconA(hInstance, MAKEINTRESOURCEA(101));
if (!RegisterClassW(&wc)) {
return 0;
}
hwnd = CreateWindowExW(
0,
L"UserCreatorFullClass",
L"User Creator & Profile Manager",
WS_OVERLAPPEDWINDOW,
CW_USEDEFAULT, CW_USEDEFAULT, 500, 410,
NULL, NULL, hInstance, NULL
);
if (!hwnd) {
return 0;
}
hFont = CreateFontW(
15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
);
if (!hFont) {
hFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
}
g_hList = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_SORT, 0, 0, 0, 0, hwnd, (HMENU)ID_LIST_USERS, hInstance, NULL);
g_hLblName = CreateWindowW(L"STATIC", L"Имя пользователя:", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd, NULL, hInstance, NULL);
g_hEditName = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0, hwnd, (HMENU)ID_EDIT_NAME, hInstance, NULL);
g_hLblPass = CreateWindowW(L"STATIC", L"Пароль:", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd, NULL, hInstance, NULL);
g_hEditPass = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0, hwnd, (HMENU)ID_EDIT_PASS, hInstance, NULL);
g_hChkAdmin = CreateWindowW(L"BUTTON", L"Администратор", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 0, 0, hwnd, (HMENU)ID_CHK_ADMIN, hInstance, NULL);
g_hBtnCreate = CreateWindowW(L"BUTTON", L"Создать профиль", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd, (HMENU)ID_BTN_CREATE, hInstance, NULL);
g_hBtnConfirm = CreateWindowW(L"BUTTON", L"Подтвердить изменения", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd, (HMENU)ID_BTN_CONFIRM, hInstance, NULL);
g_hBtnAvatar = CreateWindowW(L"BUTTON", L"Задать аватар...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd, (HMENU)ID_BTN_AVATAR, hInstance, NULL);
g_hBtnDelete = CreateWindowW(L"BUTTON", L"Удалить профиль", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd, (HMENU)ID_BTN_DELETE, hInstance, NULL);
g_hBtnSwitch = CreateWindowW(L"BUTTON", L"Войти в профиль", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd, (HMENU)ID_BTN_SWITCH, hInstance, NULL);
g_hBtnRefresh = CreateWindowW(L"BUTTON", L"Обновить список", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd, (HMENU)ID_BTN_REFRESH, hInstance, NULL);
SendMessageW(g_hList, WM_SETFONT, (WPARAM)hFont, TRUE);
SendMessageW(g_hLblName, WM_SETFONT, (WPARAM)hFont, TRUE);
SendMessageW(g_hEditName, WM_SETFONT, (WPARAM)hFont, TRUE);
SendMessageW(g_hLblPass, WM_SETFONT, (WPARAM)hFont, TRUE);
SendMessageW(g_hEditPass, WM_SETFONT, (WPARAM)hFont, TRUE);
SendMessageW(g_hChkAdmin, WM_SETFONT, (WPARAM)hFont, TRUE);
SendMessageW(g_hBtnCreate, WM_SETFONT, (WPARAM)hFont, TRUE);
SendMessageW(g_hBtnConfirm, WM_SETFONT, (WPARAM)hFont, TRUE);
SendMessageW(g_hBtnAvatar, WM_SETFONT, (WPARAM)hFont, TRUE);
SendMessageW(g_hBtnDelete, WM_SETFONT, (WPARAM)hFont, TRUE);
SendMessageW(g_hBtnSwitch, WM_SETFONT, (WPARAM)hFont, TRUE);
SendMessageW(g_hBtnRefresh, WM_SETFONT, (WPARAM)hFont, TRUE);
LayoutControls(hwnd);
RefreshUserList();
ShowWindow(hwnd, nCmdShow);
UpdateWindow(hwnd);
while (GetMessageW(&msg, NULL, 0, 0) > 0) {
TranslateMessage(&msg);
DispatchMessageW(&msg);
}
DeleteObject(hFont);
return 0;
}