#include "renderlayer.h"

#if defined RENDERTYPESDL && !defined __APPLE__ && !defined EDUKE32_TOUCH_DEVICES
extern "C" {
static Uint8 iconPixel[] = {0, 0, 0, 0};
struct sdlappicon sdlappicon = {1, 1, iconPixel};
}
#endif

#ifdef STARTUP_SETUP_WINDOW
#include "config.h"
#include "startwin.game.h"
#include "../rsrc/startwin.h"

#include <windows.h>
#include <shlobj.h>

namespace
{
HWND dialog;
const char *contentOverride;
int done = -1;

struct Resolution { int width, height; };
constexpr Resolution resolutions[] = {
    {640, 480}, {800, 600}, {1024, 768}, {1280, 720}, {1280, 960},
    {1366, 768}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}
};

void addMode(HWND hwnd, int index, int width, int height)
{
    char label[32];
    Bsnprintf(label, sizeof(label), "%d x %d", width, height);
    SendDlgItemMessageA(hwnd, IDC_VIDEO_MODE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    SendDlgItemMessageA(hwnd, IDC_VIDEO_MODE, CB_SETITEMDATA, index, MAKELPARAM(width, height));
}

void populate(HWND hwnd)
{
    auto const &config = lameduke::gSetup;
    SetDlgItemTextA(hwnd, IDC_CONTENT, contentOverride ? contentOverride : config.content);
    SendDlgItemMessage(hwnd, IDC_CONTENT, EM_LIMITTEXT, sizeof(config.content) - 1, 0);
    EnableWindow(GetDlgItem(hwnd, IDC_CONTENT), contentOverride == nullptr);
    EnableWindow(GetDlgItem(hwnd, IDC_BROWSE), contentOverride == nullptr);

    int selected = ARRAY_SIZE(resolutions);
    SendDlgItemMessage(hwnd, IDC_VIDEO_MODE, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < ARRAY_SSIZE(resolutions); ++i)
    {
        auto const &mode = resolutions[i];
        addMode(hwnd, i, mode.width, mode.height);
        if (mode.width == config.width && mode.height == config.height)
            selected = i;
    }
    if (selected == ARRAY_SIZE(resolutions))
        addMode(hwnd, selected, config.width, config.height);
    SendDlgItemMessage(hwnd, IDC_VIDEO_MODE, CB_SETCURSEL, selected, 0);

    CheckDlgButton(hwnd, IDC_FULLSCREEN, config.fullscreen);
    CheckDlgButton(hwnd, IDC_POLYMOST, config.depth > 8);
#ifndef USE_OPENGL
    EnableWindow(GetDlgItem(hwnd, IDC_POLYMOST), FALSE);
#endif
    CheckDlgButton(hwnd, IDC_SOUND, config.effects);
    CheckDlgButton(hwnd, IDC_MUSIC, config.music);
    CheckDlgButton(hwnd, IDC_SHOW_LAUNCHER, config.showLauncher);
}

void browseContent(HWND hwnd)
{
    BROWSEINFOA browse{};
    browse.hwndOwner = hwnd;
    browse.lpszTitle = "Select the folder containing GAME.CON and TILES000.ART";
    HRESULT const apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    browse.ulFlags = BIF_RETURNONLYFSDIRS | (SUCCEEDED(apartment) ? BIF_NEWDIALOGSTYLE : 0);

    if (auto *folder = SHBrowseForFolderA(&browse))
    {
        char path[MAX_PATH];
        if (SHGetPathFromIDListA(folder, path))
            SetDlgItemTextA(hwnd, IDC_CONTENT, path);
        CoTaskMemFree(folder);
    }
    if (SUCCEEDED(apartment))
        CoUninitialize();
}

INT_PTR CALLBACK dialogProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM)
{
    switch (message)
    {
    case WM_COMMAND:
        switch (LOWORD(wparam))
        {
        case IDC_BROWSE:
            browseContent(hwnd);
            return TRUE;
        case IDOK:
        {
            auto &config = lameduke::gSetup;
            char content[BMAX_PATH];
            GetDlgItemTextA(hwnd, IDC_CONTENT, content, sizeof(content));
            char check[BMAX_PATH + 12];
            Bsnprintf(check, sizeof(check), "%s/GAME.CON", content);
            DWORD const attributes = GetFileAttributesA(check);
            if (!*content || attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY))
            {
                MessageBoxA(hwnd, "Choose the folder containing GAME.CON.", "LameDuke Setup", MB_OK | MB_ICONWARNING);
                return TRUE;
            }
            if (!contentOverride)
                Bstrncpyz(config.content, content, sizeof(config.content));

            auto const selected = SendDlgItemMessage(hwnd, IDC_VIDEO_MODE, CB_GETCURSEL, 0, 0);
            auto const size = SendDlgItemMessage(hwnd, IDC_VIDEO_MODE, CB_GETITEMDATA, selected, 0);
            config.width = LOWORD(size);
            config.height = HIWORD(size);
            config.depth = IsDlgButtonChecked(hwnd, IDC_POLYMOST) ? 32 : 8;
            config.fullscreen = IsDlgButtonChecked(hwnd, IDC_FULLSCREEN);
            config.effects = IsDlgButtonChecked(hwnd, IDC_SOUND);
            config.music = IsDlgButtonChecked(hwnd, IDC_MUSIC);
            config.showLauncher = IsDlgButtonChecked(hwnd, IDC_SHOW_LAUNCHER);
            done = 1;
            return TRUE;
        }
        case IDCANCEL:
            done = 0;
            return TRUE;
        }
        break;

    case WM_CLOSE:
        done = 0;
        return TRUE;
    }
    return FALSE;
}
}

void startwin_set_content_override(const char *assets) { contentOverride = assets; }

int32_t startwin_open() { return 0; }

int32_t startwin_close()
{
    if (dialog)
        DestroyWindow(dialog);
    dialog = nullptr;
    return 0;
}

bool startwin_isopen() { return dialog != nullptr && IsWindowVisible(dialog); }
int32_t startwin_puts(const char *) { return 0; }

int32_t startwin_settitle(const char *title)
{
    if (dialog)
        SetWindowTextA(dialog, title);
    return 0;
}

int32_t startwin_idle(void *message)
{
    return dialog && message && IsDialogMessageA(dialog, static_cast<MSG *>(message));
}

int32_t startwin_run()
{
    if (!dialog)
        dialog = CreateDialogParamA(GetModuleHandleA(nullptr), MAKEINTRESOURCEA(WIN_STARTWIN), nullptr, dialogProc, 0);
    if (!dialog)
        return 0;
    done = -1;
    populate(dialog);
    ShowWindow(dialog, SW_SHOW);
    MSG message;
    while (done < 0 && GetMessageA(&message, nullptr, 0, 0) > 0)
    {
        if (!IsDialogMessageA(dialog, &message))
        {
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
    }
    ShowWindow(dialog, SW_HIDE);
    return done == 1;
}
#endif
