#include <windows.h>
#include <shellapi.h>
#include <gdiplus.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

using namespace Gdiplus;

void PrintW(const wchar_t* text) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD written = 0;
    WriteConsoleW(hOut, text, (DWORD)wcslen(text), &written, NULL);
}

void ReadLineW(wchar_t* buffer, DWORD maxLen) {
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    DWORD read = 0;
    if (ReadConsoleW(hIn, buffer, maxLen - 1, &read, NULL)) {
        buffer[read] = L'\0';
    } else {
        buffer[0] = L'\0';
    }
}

int GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0;
    UINT size = 0;
    GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;

    ImageCodecInfo* pImageCodecInfo = (ImageCodecInfo*)(malloc(size));
    if (pImageCodecInfo == NULL) return -1;

    GetImageEncoders(num, size, pImageCodecInfo);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pImageCodecInfo[j].MimeType, format) == 0) {
            *pClsid = pImageCodecInfo[j].Clsid;
            free(pImageCodecInfo);
            return j;
        }
    }
    free(pImageCodecInfo);
    return -1;
}

BYTE RgbToVga216(BYTE r, BYTE g, BYTE b) {
    int ri = (r * 5 + 127) / 255;
    int gi = (g * 5 + 127) / 255;
    int bi = (b * 5 + 127) / 255;
    return (BYTE)(ri * 36 + gi * 6 + bi);
}

void CleanStringW(wchar_t* str) {
    size_t len = wcslen(str);
    while (len > 0 && (str[len - 1] == L'\n' || str[len - 1] == L'\r' || str[len - 1] == L' ' || str[len - 1] == L'\"')) {
        str[len - 1] = L'\0';
        len--;
    }
    if (str[0] == L'\"') {
        memmove(str, str + 1, len * sizeof(wchar_t));
    }
}

void SanitizeFileNameW(wchar_t* name) {
    const wchar_t* invalid = L"\\/:*?\"<>|";
    for (size_t i = 0; name[i] != L'\0'; i++) {
        if (wcschr(invalid, name[i]) != NULL) {
            name[i] = L'_';
        }
    }
}

int main() {
    srand((unsigned int)time(NULL));

    wchar_t inputPath[MAX_PATH];
    ZeroMemory(inputPath, sizeof(inputPath));

    int argcW = 0;
    LPWSTR* argvW = CommandLineToArgvW(GetCommandLineW(), &argcW);

    PrintW(L"=== ImageToMBR v1.6 ===\n");

    if (argvW && argcW > 1) {
        wcsncpy(inputPath, argvW[1], MAX_PATH - 1);
        inputPath[MAX_PATH - 1] = L'\0';
        CleanStringW(inputPath);
        PrintW(L"Выбранный файл: ");
        PrintW(inputPath);
        PrintW(L"\n");
    } else {
        PrintW(L"Введите путь к изображению (или перетащите файл на окно): ");
        ReadLineW(inputPath, MAX_PATH);
        CleanStringW(inputPath);
    }

    if (argvW) {
        LocalFree(argvW);
    }

    if (wcslen(inputPath) == 0) {
        PrintW(L"Ошибка: путь к изображению не указан.\n");
        system("pause");
        return 1;
    }

    if (GetFileAttributesW(inputPath) == INVALID_FILE_ATTRIBUTES) {
        PrintW(L"Ошибка: указанный файл не найден!\n");
        system("pause");
        return 1;
    }

    wchar_t outputName[MAX_PATH];
    ZeroMemory(outputName, sizeof(outputName));
    PrintW(L"Введите название MBR (или нажмите Enter для output.bin): ");
    ReadLineW(outputName, MAX_PATH - 5);
    CleanStringW(outputName);
    SanitizeFileNameW(outputName);

    if (wcslen(outputName) == 0) {
        wcscpy(outputName, L"output.bin");
    } else if (wcschr(outputName, L'.') == NULL) {
        wcscat(outputName, L".bin");
    }

    GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken;
    if (GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL) != Ok) {
        PrintW(L"Ошибка инициализации GDI+.\n");
        system("pause");
        return 1;
    }

    Bitmap* srcBmp = new Bitmap(inputPath);
    if (!srcBmp || srcBmp->GetLastStatus() != Ok) {
        PrintW(L"Ошибка: не удалось открыть изображение.\n");
        if (srcBmp) delete srcBmp;
        GdiplusShutdown(gdiplusToken);
        system("pause");
        return 1;
    }

    PrintW(L"Обработка изображения и растягивание в 320x320 через TEMP...\n");

    wchar_t tempDir[MAX_PATH];
    GetTempPathW(MAX_PATH, tempDir);

    wchar_t tempFile[MAX_PATH];
    _snwprintf(tempFile, MAX_PATH - 1, L"%smbr_%04X%04X.bmp", tempDir, rand() & 0xFFFF, rand() & 0xFFFF);
    tempFile[MAX_PATH - 1] = L'\0';

    Bitmap* resizedBmp = new Bitmap(320, 320, PixelFormat24bppRGB);
    Graphics* g = Graphics::FromImage(resizedBmp);
    g->SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g->DrawImage(srcBmp, 0, 0, 320, 320);

    CLSID bmpClsid;
    if (GetEncoderClsid(L"image/bmp", &bmpClsid) == -1) {
        PrintW(L"Ошибка: BMP-кодировщик не найден.\n");
        delete g;
        delete resizedBmp;
        delete srcBmp;
        GdiplusShutdown(gdiplusToken);
        system("pause");
        return 1;
    }

    if (resizedBmp->Save(tempFile, &bmpClsid, NULL) != Ok) {
        PrintW(L"Ошибка сохранения временного файла в TEMP.\n");
        delete g;
        delete resizedBmp;
        delete srcBmp;
        GdiplusShutdown(gdiplusToken);
        system("pause");
        return 1;
    }

    delete g;
    delete resizedBmp;
    delete srcBmp;

    Bitmap* tempBmp = new Bitmap(tempFile);
    if (!tempBmp || tempBmp->GetLastStatus() != Ok) {
        PrintW(L"Ошибка чтения обработанного изображения из TEMP.\n");
        if (tempBmp) delete tempBmp;
        DeleteFileW(tempFile);
        GdiplusShutdown(gdiplusToken);
        system("pause");
        return 1;
    }

    std::vector<BYTE> vgaPixels(320 * 200);
    for (int y = 0; y < 200; y++) {
        int srcY = (y * 320) / 200;
        for (int x = 0; x < 320; x++) {
            Color c;
            tempBmp->GetPixel(x, srcY, &c);
            vgaPixels[y * 320 + x] = RgbToVga216(c.GetR(), c.GetG(), c.GetB());
        }
    }

    delete tempBmp;
    DeleteFileW(tempFile);
    GdiplusShutdown(gdiplusToken);

    BYTE paletteSector[1024];
    ZeroMemory(paletteSector, sizeof(paletteSector));
    int pIdx = 0;
    for (int r = 0; r < 6; r++) {
        for (int gg = 0; gg < 6; gg++) {
            for (int b = 0; b < 6; b++) {
                paletteSector[pIdx++] = (BYTE)((r * 63) / 5);
                paletteSector[pIdx++] = (BYTE)((gg * 63) / 5);
                paletteSector[pIdx++] = (BYTE)((b * 63) / 5);
            }
        }
    }

    PrintW(L"Генерация машинного кода MBR...\n");

    BYTE bootSector[512];
    ZeroMemory(bootSector, sizeof(bootSector));

    const BYTE machineCode[] = {
        0xFA,
        0x31, 0xC0,
        0x8E, 0xD8,
        0x8E, 0xC0,
        0x8E, 0xD0,
        0xBC, 0x00, 0x7C,
        0xFB,
        0x88, 0x16, 0xFC, 0x7D,

        0xB8, 0x13, 0x00,
        0xCD, 0x10,

        0x8A, 0x16, 0xFC, 0x7D,
        0xB4, 0x08,
        0xCD, 0x13,
        0x80, 0xE1, 0x3F,
        0x88, 0x0E, 0xFD, 0x7D,
        0xFE, 0xC6,
        0x88, 0x36, 0xFE, 0x7D,

        0xB8, 0x00, 0x08,
        0x8E, 0xC0,
        0x31, 0xDB,
        0xB9, 0x02, 0x00,
        0xB6, 0x00,
        0x8A, 0x16, 0xFC, 0x7D,
        0xB8, 0x02, 0x02,
        0xCD, 0x13,

        0x1E,
        0xB8, 0x00, 0x08,
        0x8E, 0xD8,
        0x31, 0xF6,
        0xBA, 0xC8, 0x03,
        0xB0, 0x00,
        0xEE,
        0x42,
        0xB9, 0x00, 0x03,
        0xFC,
        0xF3, 0x6E,
        0x1F,

        0xBF, 0x03, 0x00,
        0xBE, 0x00, 0xA0,

        0x8E, 0xC6,
        0x31, 0xDB,

        0x89, 0xF8,
        0x31, 0xD2,
        0x30, 0xED,
        0x8A, 0x0E, 0xFD, 0x7D,
        0xF7, 0xF1,
        0xFE, 0xC2,
        0x88, 0xD1,

        0x31, 0xD2,
        0x8A, 0x1E, 0xFE, 0x7D,
        0xF7, 0xF3,
        0x88, 0xD6,
        0x88, 0xC5,

        0x8A, 0x16, 0xFC, 0x7D,
        0xB8, 0x01, 0x02,
        0xCD, 0x13,

        0x83, 0xC6, 0x20,
        0x47,
        0x81, 0xFF, 0x80, 0x00,
        0x72, 0xC9,

        0xFA,
        0xF4,
        0xEB, 0xFD
    };

    memcpy(bootSector, machineCode, sizeof(machineCode));
    bootSector[510] = 0x55;
    bootSector[511] = 0xAA;

    FILE* outFile = _wfopen(outputName, L"wb");
    if (!outFile) {
        PrintW(L"Ошибка создания выходного файла MBR!\n");
        system("pause");
        return 1;
    }

    fwrite(bootSector, 1, 512, outFile);
    fwrite(paletteSector, 1, 1024, outFile);
    fwrite(&vgaPixels[0], 1, vgaPixels.size(), outFile);
    fclose(outFile);

    PrintW(L"Успех! Валидный загрузочный образ сохранён в файл: ");
    PrintW(outputName);
    PrintW(L" (65536 байт).\n");
    system("pause");
    return 0;
}
