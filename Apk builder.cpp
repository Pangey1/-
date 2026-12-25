#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>

using namespace Gdiplus;

enum ControlIds {
    ID_EDIT_APPNAME = 101,
    ID_EDIT_PKGNAME,
    ID_EDIT_VERNAME,
    ID_EDIT_JAVA,
    ID_BTN_BROWSE_JAVA,
    ID_EDIT_ASSETS,
    ID_BTN_BROWSE_ASSETS,
    ID_EDIT_ICON,
    ID_BTN_BROWSE_ICON,
    ID_COMBO_MINSDK,
    ID_COMBO_TARGETSDK,
    ID_COMBO_ORIENT,
    ID_CHK_LAUNCHER,
    ID_EDIT_SDK,
    ID_EDIT_JDK,
    ID_EDIT_OUTAPK,
    ID_BTN_BUILD,
    ID_BTN_INSTALL,
    ID_EDIT_LOG
};

HWND g_hWnd = NULL;
HFONT g_hFontUi = NULL;
HFONT g_hFontBold = NULL;
HFONT g_hFontLog = NULL;

HWND g_hEditAppName, g_hEditPkgName, g_hEditVerName;
HWND g_hEditJava, g_hEditAssets, g_hEditIcon;
HWND g_hComboMinSdk, g_hComboTargetSdk, g_hComboOrient;
HWND g_hChkLauncher;
HWND g_hEditSdk, g_hEditJdk, g_hEditOutApk;
HWND g_hBtnBuild, g_hBtnInstall, g_hEditLog;

Bitmap* g_pPreviewIcon = NULL;
RECT g_rcIconPreview = { 560, 145, 656, 241 };

struct SdkOption {
    int api;
    const wchar_t* label;
};

const int SDK_OPT_COUNT = 8;
SdkOption g_sdkOptions[SDK_OPT_COUNT] = {
    { 19, L"API 19 (Android 4.4.4 KitKat)" },
    { 21, L"API 21 (Android 5.0 Lollipop)" },
    { 24, L"API 24 (Android 7.0 Nougat)" },
    { 28, L"API 28 (Android 9.0 Pie)" },
    { 29, L"API 29 (Android 10)" },
    { 31, L"API 31 (Android 12)" },
    { 33, L"API 33 (Android 13)" },
    { 34, L"API 34 (Android 14)" }
};

void AppendLog(const std::wstring& text) {
    int len = GetWindowTextLengthW(g_hEditLog);
    SendMessageW(g_hEditLog, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    std::wstring line = text + L"\r\n";
    SendMessageW(g_hEditLog, EM_REPLACESEL, FALSE, (LPARAM)line.c_str());
}

std::wstring GetCtrlText(HWND hCtrl) {
    int len = GetWindowTextLengthW(hCtrl);
    if (len <= 0) return L"";
    std::vector<wchar_t> buf(len + 1);
    int zero = 0;
    GetWindowTextW(hCtrl, &buf[zero], len + 1);
    return std::wstring(&buf[zero]);
}

bool FileExistsW(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

bool DirExistsW(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY));
}

std::wstring FindLatestSubDir(const std::wstring& parentDir) {
    WIN32_FIND_DATAW fd;
    std::wstring pattern = parentDir + L"\\*";
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return L"";
    std::wstring best = L"";
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.') {
            std::wstring name = fd.cFileName;
            if (name > best) best = name;
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    return best.empty() ? L"" : (parentDir + L"\\" + best);
}

void AutoDetectPaths() {
    const int sdkPathsCount = 3;
    const wchar_t* sdkCandidates[sdkPathsCount] = {
        L"C:\\Program Files (x86)\\Android\\android-sdk",
        L"C:\\Android\\android-sdk",
        L"D:\\Android\\android-sdk"
    };
    for (int i = 0; i < sdkPathsCount; ++i) {
        if (DirExistsW(sdkCandidates[i])) {
            SetWindowTextW(g_hEditSdk, sdkCandidates[i]);
            break;
        }
    }

    std::wstring foundJdk = L"";
    const int baseJdkDirsCount = 5;
    const wchar_t* baseJdkDirs[baseJdkDirsCount] = {
        L"C:\\Program Files\\Android\\Android Studio\\jbr",
        L"C:\\Program Files\\Android\\Android Studio\\jre",
        L"C:\\Program Files\\Microsoft",
        L"C:\\Program Files\\Eclipse Adoptium",
        L"C:\\Program Files\\Android\\jdk"
    };

    for (int i = 0; i < baseJdkDirsCount; ++i) {
        if (FileExistsW(std::wstring(baseJdkDirs[i]) + L"\\bin\\javac.exe")) {
            foundJdk = baseJdkDirs[i];
            break;
        }
        if (DirExistsW(baseJdkDirs[i])) {
            std::wstring sub = FindLatestSubDir(baseJdkDirs[i]);
            if (!sub.empty()) {
                if (FileExistsW(sub + L"\\bin\\javac.exe")) {
                    foundJdk = sub;
                    break;
                }
                std::wstring sub2 = FindLatestSubDir(sub);
                if (!sub2.empty() && FileExistsW(sub2 + L"\\bin\\javac.exe")) {
                    foundJdk = sub2;
                    break;
                }
            }
        }
    }

    if (!foundJdk.empty()) {
        SetWindowTextW(g_hEditJdk, foundJdk.c_str());
    }
}
void LoadIconPreview(const std::wstring& iconPath) {
    if (g_pPreviewIcon) {
        delete g_pPreviewIcon;
        g_pPreviewIcon = NULL;
    }
    std::wstring cleanPath = iconPath;
    while (!cleanPath.empty() && (cleanPath.front() == L'\"' || cleanPath.front() == L' ')) cleanPath.erase(cleanPath.begin());
    while (!cleanPath.empty() && (cleanPath.back() == L'\"' || cleanPath.back() == L' ')) cleanPath.pop_back();

    if (!cleanPath.empty() && FileExistsW(cleanPath)) {
        g_pPreviewIcon = Bitmap::FromFile(cleanPath.c_str());
        if (g_pPreviewIcon && g_pPreviewIcon->GetLastStatus() != Ok) {
            delete g_pPreviewIcon;
            g_pPreviewIcon = NULL;
        }
    }
    InvalidateRect(g_hWnd, &g_rcIconPreview, TRUE);
}

std::wstring BrowseFileDialog(HWND hOwner, const wchar_t* filter) {
    const int bufSize = 1024;
    wchar_t fileBuf[bufSize] = { 0 };
    OPENFILENAMEW ofn = { sizeof(OPENFILENAMEW) };
    ofn.hwndOwner = hOwner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = bufSize;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) {
        return std::wstring(fileBuf);
    }
    return L"";
}

std::wstring BrowseFolderDialog(HWND hOwner, const wchar_t* title) {
    const int bufSize = 1024;
    wchar_t pathBuf[bufSize] = { 0 };
    BROWSEINFOW bi = { 0 };
    bi.hwndOwner = hOwner;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        SHGetPathFromIDListW(pidl, pathBuf);
        CoTaskMemFree(pidl);
        return std::wstring(pathBuf);
    }
    return L"";
}

int RunCommandCapture(const std::wstring& cmdLine, std::wstring& outText) {
    SECURITY_ATTRIBUTES sa = { sizeof(SECURITY_ATTRIBUTES), NULL, TRUE };
    HANDLE hRead = NULL, hWrite = NULL;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) return -1;
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = { sizeof(STARTUPINFOW) };
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;

    PROCESS_INFORMATION pi = { 0 };
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(0);
    int zero = 0;

    if (!CreateProcessW(NULL, &cmdBuf[zero], NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(hRead);
        CloseHandle(hWrite);
        outText = L"Ошибка запуска процесса: " + cmdLine;
        return -1;
    }

    CloseHandle(hWrite);

    std::string rawOut;
    const int chunkSize = 512;
    char buffer[chunkSize];
    DWORD bytesRead = 0;
    while (ReadFile(hRead, buffer, chunkSize - 1, &bytesRead, NULL) && bytesRead > 0) {
        buffer[bytesRead] = '\0';
        rawOut += buffer;
    }
    CloseHandle(hRead);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    if (!rawOut.empty()) {
        int wLen = MultiByteToWideChar(CP_ACP, 0, rawOut.c_str(), -1, NULL, 0);
        if (wLen > 0) {
            std::vector<wchar_t> wBuf(wLen);
            MultiByteToWideChar(CP_ACP, 0, rawOut.c_str(), -1, &wBuf[zero], wLen);
            outText = &wBuf[zero];
        }
    } else {
        outText = L"";
    }
    return (int)exitCode;
}

std::string WideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), (int)wstr.size(), NULL, 0, NULL, NULL);
    std::vector<char> buf(len);
    int zero = 0;
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), (int)wstr.size(), &buf[zero], len, NULL, NULL);
    return std::string(&buf[zero], len);
}
std::wstring IntToWStr(int v) { wchar_t b[32]; swprintf(b, L"%d", v); return b; }
void BuildApkProcess() {
    SendMessageW(g_hEditLog, EM_SETSEL, 0, -1);
    SendMessageW(g_hEditLog, EM_REPLACESEL, FALSE, (LPARAM)L"");
    SetWindowTextW(g_hEditLog, L"");
    UpdateWindow(g_hEditLog);

    std::wstring prevOutApk = GetCtrlText(g_hEditOutApk);
    if (!prevOutApk.empty() && FileExistsW(prevOutApk)) {
        DeleteFileW(prevOutApk.c_str());
    }

    AppendLog(L"=== Запуск чистой сборки APK (Native C++ Builder) ===");

    std::wstring appName = GetCtrlText(g_hEditAppName);
    std::wstring pkgName = GetCtrlText(g_hEditPkgName);
    std::wstring verName = GetCtrlText(g_hEditVerName);
    std::wstring javaFile = GetCtrlText(g_hEditJava);
    std::wstring assetsDir = GetCtrlText(g_hEditAssets);
    std::wstring iconFile = GetCtrlText(g_hEditIcon);
    std::wstring sdkDir = GetCtrlText(g_hEditSdk);
    std::wstring jdkDir = GetCtrlText(g_hEditJdk);
    std::wstring outApk = GetCtrlText(g_hEditOutApk);

    int minIdx = (int)SendMessageW(g_hComboMinSdk, CB_GETCURSEL, 0, 0);
    int tgtIdx = (int)SendMessageW(g_hComboTargetSdk, CB_GETCURSEL, 0, 0);
    int orientIdx = (int)SendMessageW(g_hComboOrient, CB_GETCURSEL, 0, 0);
    bool addLauncher = (SendMessageW(g_hChkLauncher, BM_GETCHECK, 0, 0) == BST_CHECKED);

    int minSdk = (minIdx >= 0 && minIdx < SDK_OPT_COUNT) ? g_sdkOptions[minIdx].api : 19;
    int tgtSdk = (tgtIdx >= 0 && tgtIdx < SDK_OPT_COUNT) ? g_sdkOptions[tgtIdx].api : 34;

    if (!FileExistsW(javaFile)) {
        AppendLog(L"[ОШИБКА] Не найден исходный .java файл приложения!");
        return;
    }
    if (!DirExistsW(sdkDir) || !DirExistsW(jdkDir)) {
        AppendLog(L"[ОШИБКА] Проверьте пути к Android SDK и JDK!");
        return;
    }

    std::wstring buildTools = FindLatestSubDir(sdkDir + L"\\build-tools");
    std::wstring platformDir = FindLatestSubDir(sdkDir + L"\\platforms");
    std::wstring androidJar = platformDir + L"\\android.jar";
    std::wstring aaptExe = buildTools + L"\\aapt.exe";
    std::wstring zipalignExe = buildTools + L"\\zipalign.exe";
    std::wstring d8Jar = buildTools + L"\\lib\\d8.jar";
    std::wstring apksignerBat = buildTools + L"\\apksigner.bat";
    std::wstring javacExe = jdkDir + L"\\bin\\javac.exe";
    std::wstring javaExe = jdkDir + L"\\bin\\java.exe";
    std::wstring keytoolExe = jdkDir + L"\\bin\\keytool.exe";

    if (!FileExistsW(aaptExe) || !FileExistsW(androidJar) || !FileExistsW(javacExe)) {
        AppendLog(L"[ОШИБКА] Не найдены aapt.exe, android.jar или javac.exe!");
        return;
    }

    size_t slashPos = javaFile.find_last_of(L"\\/");
    size_t dotPos = javaFile.find_last_of(L'.');
    std::wstring className = javaFile.substr(slashPos + 1, dotPos - slashPos - 1);

    const int tmpSize = 512;
    wchar_t tempPath[tmpSize];
    GetTempPathW(tmpSize, tempPath);
    std::wstring workDir = std::wstring(tempPath) + L"CppApkBuilderWork";
    system(("rmdir /s /q \"" + WideToUtf8(workDir) + "\" >nul 2>&1").c_str());
    CreateDirectoryW(workDir.c_str(), NULL);
    CreateDirectoryW((workDir + L"\\res").c_str(), NULL);
    CreateDirectoryW((workDir + L"\\res\\drawable").c_str(), NULL);
    CreateDirectoryW((workDir + L"\\obj").c_str(), NULL);

    if (FileExistsW(iconFile)) {
        CopyFileW(iconFile.c_str(), (workDir + L"\\res\\drawable\\ic_launcher.png").c_str(), FALSE);
    }

    std::wstring manifestPath = workDir + L"\\AndroidManifest.xml";
    FILE* fMan = _wfopen(manifestPath.c_str(), L"wb");
    if (!fMan) {
        AppendLog(L"[ОШИБКА] Не удалось создать AndroidManifest.xml");
        return;
    }

    std::string orientStr = (orientIdx == 0) ? "landscape" : ((orientIdx == 1) ? "portrait" : "unspecified");
    std::string launcherXml = addLauncher
        ? "                <category android:name=\"android.intent.category.LAUNCHER\" />\n"
        : "                <category android:name=\"android.intent.category.DEFAULT\" />\n";
    std::string iconAttr = FileExistsW(iconFile) ? "        android:icon=\"@drawable/ic_launcher\"\n" : "";

    const int verBufSize = 64;
    char verBuf[verBufSize];
    sprintf(verBuf, "%d", minSdk);
    std::string minSdkStr = verBuf;
    sprintf(verBuf, "%d", tgtSdk);
    std::string tgtSdkStr = verBuf;

    int vCode = _wtoi(verName.c_str());
    if (vCode < 1) vCode = 1;
    sprintf(verBuf, "%d", vCode);
    std::string vCodeStr = verBuf;

    std::string pkgUtf8 = WideToUtf8(pkgName);
    std::string clsUtf8 = WideToUtf8(className);
    std::string appUtf8 = WideToUtf8(appName);
    std::string verUtf8 = WideToUtf8(verName);
        std::string ns = "http://schemas.android.com/apk/res/android";

    std::string xml =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        "<manifest xmlns:android=\"" + ns + "\"\n"
        "    package=\"" + pkgUtf8 + "\"\n"
        "    android:versionCode=\"" + vCodeStr + "\"\n"
        "    android:versionName=\"" + verUtf8 + "\">\n\n"
        "    <uses-sdk\n"
        "        android:minSdkVersion=\"" + minSdkStr + "\"\n"
        "        android:targetSdkVersion=\"" + tgtSdkStr + "\" />\n\n"
        "    <application\n"
        "        android:allowBackup=\"false\"\n"
        "        android:hasCode=\"true\"\n"
        "        android:hardwareAccelerated=\"true\"\n"
        + iconAttr +
        "        android:label=\"" + appUtf8 + "\">\n"
        "        <activity\n"
        "            android:name=\"." + clsUtf8 + "\"\n"
        "            android:exported=\"true\"\n"
        "            android:screenOrientation=\"" + orientStr + "\"\n"
        "            android:label=\"" + appUtf8 + "\">\n"
        "            <intent-filter>\n"
        "                <action android:name=\"android.intent.action.MAIN\" />\n"
        + launcherXml +
        "            </intent-filter>\n"
        "        </activity>\n"
        "    </application>\n"
        "</manifest>\n";

    fwrite(xml.c_str(), 1, xml.size(), fMan);
    fclose(fMan);
    AppendLog(L"[1/5] AndroidManifest.xml сформирован (minSdk=" + IntToWStr(minSdk) + L", targetSdk=" + IntToWStr(tgtSdk) + L").");

    std::wstring outLog;
    std::wstring cmdJavac = L"\"" + javacExe + L"\" -encoding UTF-8 -source 1.8 -target 1.8 -bootclasspath \"" + androidJar + L"\" -d \"" + workDir + L"\\obj\" \"" + javaFile + L"\"";
    int res = RunCommandCapture(cmdJavac, outLog);
    if (res != 0) {
        AppendLog(L"[ОШИБКА JAVAC]:\r\n" + outLog);
        return;
    }
    AppendLog(L"[2/5] Java-код приложения успешно скомпилирован.");

    std::wstring pkgSubPath = pkgName;
    for (size_t i = 0; i < pkgSubPath.size(); ++i) {
        if (pkgSubPath[i] == L'.') pkgSubPath[i] = L'\\';
    }
    std::wstring classDir = workDir + L"\\obj\\" + pkgSubPath;
    std::wstring cmdD8 = L"cmd /c \"cd /d \"" + classDir + L"\" && \"" + javaExe + L"\" -cp \"" + d8Jar + L"\" com.android.tools.r8.D8 --min-api " + IntToWStr(minSdk) + L" --output \"" + workDir + L"\" *.class\"";
    res = RunCommandCapture(cmdD8, outLog);
    if (res != 0 || !FileExistsW(workDir + L"\\classes.dex")) {
        AppendLog(L"[ОШИБКА D8 DEX]:\r\n" + outLog);
        return;
    }
    AppendLog(L"[3/5] Байт-код classes.dex собран.");

    std::wstring unalignedApk = workDir + L"\\unaligned.apk";
    std::wstring assetsArg = DirExistsW(assetsDir) ? (L" -A \"" + assetsDir + L"\"") : L"";
    std::wstring cmdAapt = L"\"" + aaptExe + L"\" package -f -M \"" + manifestPath + L"\" -S \"" + workDir + L"\\res\"" + assetsArg + L" -I \"" + androidJar + L"\" -F \"" + unalignedApk + L"\"";
    res = RunCommandCapture(cmdAapt, outLog);
    if (res != 0) {
        AppendLog(L"[ОШИБКА AAPT]:\r\n" + outLog);
        return;
    }

    std::wstring cmdAddDex = L"cmd /c \"cd /d \"" + workDir + L"\" && \"" + aaptExe + L"\" add unaligned.apk classes.dex\"";
    res = RunCommandCapture(cmdAddDex, outLog);
    if (res != 0) {
        AppendLog(L"[ОШИБКА AAPT ADD]:\r\n" + outLog);
        return;
    }
    AppendLog(L"[4/5] Ресурсы приложения, assets и classes.dex упакованы.");

    std::wstring alignedApk = workDir + L"\\aligned.apk";
    RunCommandCapture(L"\"" + zipalignExe + L"\" -f 4 \"" + unalignedApk + L"\" \"" + alignedApk + L"\"", outLog);

    std::wstring keystorePath = workDir + L"\\debug.keystore";
    RunCommandCapture(L"\"" + keytoolExe + L"\" -genkey -v -keystore \"" + keystorePath + L"\" -storepass android -alias androiddebugkey -keypass android -keyalg RSA -keysize 2048 -validity 10000 -dname \"CN=Android Debug,O=Android,C=US\"", outLog);

    std::wstring cmdSign = L"\"" + apksignerBat + L"\" sign --ks \"" + keystorePath + L"\" --ks-pass pass:android --key-pass pass:android --v1-signing-enabled true --v2-signing-enabled true --out \"" + outApk + L"\" \"" + alignedApk + L"\"";
    res = RunCommandCapture(cmdSign, outLog);
    if (res != 0 || !FileExistsW(outApk)) {
        AppendLog(L"[ОШИБКА ПОДПИСИ APKSIGNER]:\r\n" + outLog);
        return;
    }

    AppendLog(L"[5/5] ГОТОВО! Подписанный APK приложения создан:\r\n" + outApk);
}

void InstallApkViaAdb() {
    SendMessageW(g_hEditLog, EM_SETSEL, 0, -1);
    SendMessageW(g_hEditLog, EM_REPLACESEL, FALSE, (LPARAM)L"");

    std::wstring sdkDir = GetCtrlText(g_hEditSdk);
    std::wstring outApk = GetCtrlText(g_hEditOutApk);
    std::wstring pkgName = GetCtrlText(g_hEditPkgName);
    std::wstring javaFile = GetCtrlText(g_hEditJava);
    std::wstring adbExe = sdkDir + L"\\platform-tools\\adb.exe";

    if (!FileExistsW(adbExe) || !FileExistsW(outApk)) {
        AppendLog(L"[ОШИБКА ADB] Сначала соберите APK приложения и проверьте путь к adb.exe!");
        return;
    }

    size_t slashPos = javaFile.find_last_of(L"\\/");
    size_t dotPos = javaFile.find_last_of(L'.');
    std::wstring className = javaFile.substr(slashPos + 1, dotPos - slashPos - 1);

    std::wstring outLog;
    AppendLog(L"Установка приложения на устройство по ADB...");
    int res = RunCommandCapture(L"\"" + adbExe + L"\" install -r \"" + outApk + L"\"", outLog);
    AppendLog(outLog);
    if (res == 0) {
        RunCommandCapture(L"\"" + adbExe + L"\" shell am start -n \"" + pkgName + L"/." + className + L"\"", outLog);
        AppendLog(L"Приложение запущено на экране устройства!");
    }
}
void DrawPreview(HDC hdc) {
    Graphics g(hdc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    SolidBrush bg(Color(255, 235, 238, 242));
    Pen border(Color(255, 160, 170, 180), 1.5f);
    g.FillRectangle(&bg, g_rcIconPreview.left, g_rcIconPreview.top, 96, 96);
    g.DrawRectangle(&border, g_rcIconPreview.left, g_rcIconPreview.top, 96, 96);

    if (g_pPreviewIcon) {
        g.DrawImage(g_pPreviewIcon, g_rcIconPreview.left + 8, g_rcIconPreview.top + 8, 80, 80);
    } else {
        FontFamily ff(L"Segoe UI");
        Font f(&ff, 11, FontStyleRegular, UnitPixel);
        SolidBrush txt(Color(255, 110, 110, 110));
        StringFormat fmt;
        fmt.SetAlignment(StringAlignmentCenter);
        fmt.SetLineAlignment(StringAlignmentCenter);
        RectF r((REAL)g_rcIconPreview.left, (REAL)g_rcIconPreview.top, 96.0f, 96.0f);
        g.DrawString(L"Нет\nиконки", -1, &f, r, &fmt, &txt);
    }
}

HWND AddLabel(HWND hParent, const wchar_t* text, int x, int y, int w, int h) {
    HWND hLbl = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE, x, y, w, h, hParent, NULL, NULL, NULL);
    SendMessageW(hLbl, WM_SETFONT, (WPARAM)g_hFontUi, TRUE);
    return hLbl;
}

HWND AddEdit(HWND hParent, const wchar_t* text, int x, int y, int w, int h, int id) {
    HWND hEd = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, x, y, w, h, hParent, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageW(hEd, WM_SETFONT, (WPARAM)g_hFontUi, TRUE);
    return hEd;
}

HWND AddButton(HWND hParent, const wchar_t* text, int x, int y, int w, int h, int id, bool bold = false) {
    HWND hBtn = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, x, y, w, h, hParent, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageW(hBtn, WM_SETFONT, (WPARAM)(bold ? g_hFontBold : g_hFontUi), TRUE);
    return hBtn;
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_hWnd = hWnd;
            g_hFontUi = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            g_hFontBold = CreateFontW(15, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            g_hFontLog = CreateFontW(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Consolas");

            AddLabel(hWnd, L"Название прилож.:", 16, 16, 120, 22);
            g_hEditAppName = AddEdit(hWnd, L"My Android App", 140, 14, 210, 24, ID_EDIT_APPNAME);

            AddLabel(hWnd, L"Пакет (Package):", 370, 16, 115, 22);
            g_hEditPkgName = AddEdit(hWnd, L"com.example.myapp", 490, 14, 180, 24, ID_EDIT_PKGNAME);

            AddLabel(hWnd, L"Версия:", 16, 48, 120, 22);
            g_hEditVerName = AddEdit(hWnd, L"1.0", 140, 46, 80, 24, ID_EDIT_VERNAME);

            AddLabel(hWnd, L"Ориентация:", 240, 48, 90, 22);
            g_hComboOrient = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 335, 45, 130, 120, hWnd, (HMENU)ID_COMBO_ORIENT, NULL, NULL);
            SendMessageW(g_hComboOrient, WM_SETFONT, (WPARAM)g_hFontUi, TRUE);
            SendMessageW(g_hComboOrient, CB_ADDSTRING, 0, (LPARAM)L"Альбомная");
            SendMessageW(g_hComboOrient, CB_ADDSTRING, 0, (LPARAM)L"Портретная");
            SendMessageW(g_hComboOrient, CB_ADDSTRING, 0, (LPARAM)L"Авто");
            SendMessageW(g_hComboOrient, CB_SETCURSEL, 2, 0);

            g_hChkLauncher = CreateWindowW(L"BUTTON", L"Выставить на главный экран", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 480, 46, 195, 24, hWnd, (HMENU)ID_CHK_LAUNCHER, NULL, NULL);
            SendMessageW(g_hChkLauncher, WM_SETFONT, (WPARAM)g_hFontUi, TRUE);
            SendMessageW(g_hChkLauncher, BM_SETCHECK, BST_CHECKED, 0);

            AddLabel(hWnd, L"Min Android SDK:", 16, 82, 120, 22);
            g_hComboMinSdk = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 140, 79, 210, 180, hWnd, (HMENU)ID_COMBO_MINSDK, NULL, NULL);
            SendMessageW(g_hComboMinSdk, WM_SETFONT, (WPARAM)g_hFontUi, TRUE);

            AddLabel(hWnd, L"Target SDK:", 370, 82, 85, 22);
            g_hComboTargetSdk = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 460, 79, 210, 180, hWnd, (HMENU)ID_COMBO_TARGETSDK, NULL, NULL);
            SendMessageW(g_hComboTargetSdk, WM_SETFONT, (WPARAM)g_hFontUi, TRUE);

            for (int i = 0; i < SDK_OPT_COUNT; ++i) {
                SendMessageW(g_hComboMinSdk, CB_ADDSTRING, 0, (LPARAM)g_sdkOptions[i].label);
                SendMessageW(g_hComboTargetSdk, CB_ADDSTRING, 0, (LPARAM)g_sdkOptions[i].label);
            }
            SendMessageW(g_hComboMinSdk, CB_SETCURSEL, 0, 0);
            SendMessageW(g_hComboTargetSdk, CB_SETCURSEL, 7, 0);

            AddLabel(hWnd, L"Файл .java:", 16, 118, 120, 22);
            g_hEditJava = AddEdit(hWnd, L"", 140, 116, 330, 24, ID_EDIT_JAVA);
            AddButton(hWnd, L"Обзор...", 476, 115, 72, 26, ID_BTN_BROWSE_JAVA);

            AddLabel(hWnd, L"Папка assets:", 16, 150, 120, 22);
            g_hEditAssets = AddEdit(hWnd, L"", 140, 148, 330, 24, ID_EDIT_ASSETS);
            AddButton(hWnd, L"Обзор...", 476, 147, 72, 26, ID_BTN_BROWSE_ASSETS);

            AddLabel(hWnd, L"Иконка (.png):", 16, 182, 120, 22);
            g_hEditIcon = AddEdit(hWnd, L"", 140, 180, 330, 24, ID_EDIT_ICON);
            AddButton(hWnd, L"Обзор...", 476, 179, 72, 26, ID_BTN_BROWSE_ICON);

            AddLabel(hWnd, L"Выходной APK:", 16, 214, 120, 22);
            g_hEditOutApk = AddEdit(hWnd, L"App_built.apk", 140, 212, 408, 24, ID_EDIT_OUTAPK);

            AddLabel(hWnd, L"Android SDK:", 16, 250, 120, 22);
            g_hEditSdk = AddEdit(hWnd, L"", 140, 248, 530, 24, ID_EDIT_SDK);

            AddLabel(hWnd, L"Путь к JDK:", 16, 282, 120, 22);
            g_hEditJdk = AddEdit(hWnd, L"", 140, 280, 530, 24, ID_EDIT_JDK);

            g_hBtnBuild = AddButton(hWnd, L"🔨 Собрать APK", 16, 316, 320, 34, ID_BTN_BUILD, true);
            g_hBtnInstall = AddButton(hWnd, L"📱 Установить и запустить (ADB)", 350, 316, 320, 34, ID_BTN_INSTALL, true);

            g_hEditLog = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                16, 360, 654, 165, hWnd, (HMENU)ID_EDIT_LOG, NULL, NULL);
            SendMessageW(g_hEditLog, WM_SETFONT, (WPARAM)g_hFontLog, TRUE);

            AutoDetectPaths();
            LoadIconPreview(GetCtrlText(g_hEditIcon));
            AppendLog(L"APK Builder готов к работе! Выберите файлы приложения и нажмите «Собрать APK».");
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);

            if (id == ID_EDIT_ICON && code == EN_CHANGE) {
                LoadIconPreview(GetCtrlText(g_hEditIcon));
            } else if (id == ID_BTN_BROWSE_JAVA) {
                std::wstring p = BrowseFileDialog(hWnd, L"Java исходники (*.java)\0*.java\0Все файлы (*.*)\0*.*\0");
                if (!p.empty()) SetWindowTextW(g_hEditJava, p.c_str());
            } else if (id == ID_BTN_BROWSE_ASSETS) {
                std::wstring p = BrowseFolderDialog(hWnd, L"Выберите папку assets с ресурсами приложения");
                if (!p.empty()) SetWindowTextW(g_hEditAssets, p.c_str());
            } else if (id == ID_BTN_BROWSE_ICON) {
                std::wstring p = BrowseFileDialog(hWnd, L"PNG иконки (*.png)\0*.png\0");
                if (!p.empty()) {
                    SetWindowTextW(g_hEditIcon, p.c_str());
                    LoadIconPreview(p);
                }
            } else if (id == ID_BTN_BUILD) {
                BuildApkProcess();
            } else if (id == ID_BTN_INSTALL) {
                InstallApkViaAdb();
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hWnd, &ps);
            DrawPreview(hdc);
            EndPaint(hWnd, &ps);
            return 0;
        }
        case WM_DESTROY: {
            if (g_pPreviewIcon) delete g_pPreviewIcon;
            if (g_hFontUi) DeleteObject(g_hFontUi);
            if (g_hFontBold) DeleteObject(g_hFontBold);
            if (g_hFontLog) DeleteObject(g_hFontLog);
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    CoInitialize(NULL);
    GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken;
    GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);

    WNDCLASSEXW wc = { sizeof(WNDCLASSEXW) };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = L"NativeCppApkBuilderClass";
    RegisterClassExW(&wc);

    int winW = 700;
    int winH = 575;
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);

    HWND hWnd = CreateWindowExW(0, wc.lpszClassName, L"Android APK Builder (C++ / MinGW)",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        (screenW - winW) / 2, (screenH - winH) / 2, winW, winH, NULL, NULL, hInstance, NULL);

    ShowWindow(hWnd, nCmdShow);
    UpdateWindow(hWnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    GdiplusShutdown(gdiplusToken);
    CoUninitialize();
    return (int)msg.wParam;
}


