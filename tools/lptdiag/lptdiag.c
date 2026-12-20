/*
 * lptdiag - checks a USB-to-parallel printer cable (USB Printing Support / usbprint.sys) without
 * the print spooler, to find out why jobs stall on it.
 *
 *   lptdiag                 list the cables, with the printer ID and the parallel status lines
 *   lptdiag watch [secs]    show the status lines twice a second (default 30 s), to see them change
 *                           while you switch the laser on/off or change its panel state
 *   lptdiag send FILE [n]   write FILE straight to cable n (default 1), 4 KB at a time, with a
 *                           10 s limit per block, and report how far it got
 *   lptdiag reset [n]       send the cable a soft reset
 *
 * The status lines come from the USB printer class GET_PORT_STATUS request, which reports three
 * Centronics lines: Paper Empty (pin 12), Select (pin 13) and nFault (pin 32). Busy and nAck are
 * not reported; the adapter handles them itself.
 *
 * "send" goes to the laser like a print job: use a job file you have already checked, low power,
 * scrap material. Clear the printer's queue first (a stuck job holds the cable).
 */
#include <windows.h>
#include <setupapi.h>
#include <winioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* usbprint.h (WDK) */
#define USBPRINT_IOCTL_INDEX            0x0000
#define IOCTL_USBPRINT_GET_LPT_STATUS   CTL_CODE(FILE_DEVICE_UNKNOWN, USBPRINT_IOCTL_INDEX + 12, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_USBPRINT_GET_1284_ID      CTL_CODE(FILE_DEVICE_UNKNOWN, USBPRINT_IOCTL_INDEX + 13, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_USBPRINT_SOFT_RESET       CTL_CODE(FILE_DEVICE_UNKNOWN, USBPRINT_IOCTL_INDEX + 16, METHOD_BUFFERED, FILE_ANY_ACCESS)

static const GUID GUID_USBPRINT = { 0x28d78fad, 0x5a12, 0x11d1, { 0xae, 0x5b, 0x00, 0x00, 0xf8, 0x03, 0xa8, 0xc2 } };

#define MAXDEV 8
static WCHAR g_path[MAXDEV][512];
static int   g_n;

static void Enumerate(void)
{
    HDEVINFO h = SetupDiGetClassDevsW(&GUID_USBPRINT, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA ifd;
    DWORD i, need;

    if (h == INVALID_HANDLE_VALUE)
        return;
    for (i = 0; g_n < MAXDEV; i++) {
        BYTE buf[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + 1024];
        PSP_DEVICE_INTERFACE_DETAIL_DATA_W d = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)buf;

        ifd.cbSize = sizeof(ifd);
        if (!SetupDiEnumDeviceInterfaces(h, NULL, &GUID_USBPRINT, i, &ifd))
            break;
        d->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (SetupDiGetDeviceInterfaceDetailW(h, &ifd, d, sizeof(buf), &need, NULL))
            wcsncpy_s(g_path[g_n++], 512, d->DevicePath, _TRUNCATE);
    }
    SetupDiDestroyDeviceInfoList(h);
}

static HANDLE Open(int n)
{
    return CreateFileW(g_path[n], GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
}

/* An overlapped DeviceIoControl with a time limit. */
static BOOL Ioctl(HANDLE h, DWORD code, void *out, DWORD cb, DWORD *got, DWORD ms)
{
    OVERLAPPED ov = { 0 };
    BOOL ok;

    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok = DeviceIoControl(h, code, NULL, 0, out, cb, got, &ov);
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(ov.hEvent, ms) == WAIT_OBJECT_0)
            ok = GetOverlappedResult(h, &ov, got, FALSE);
        else {
            CancelIo(h);
            GetOverlappedResult(h, &ov, got, TRUE);
            SetLastError(WAIT_TIMEOUT);
            ok = FALSE;
        }
    }
    CloseHandle(ov.hEvent);
    return ok;
}

static int Status(HANDLE h, BYTE *st)
{
    DWORD got = 0;

    return Ioctl(h, IOCTL_USBPRINT_GET_LPT_STATUS, st, 1, &got, 3000) && got >= 1;
}

static void PrintStatus(BYTE st)
{
    int pe = (st & 0x20) != 0, sel = (st & 0x10) != 0, noerr = (st & 0x08) != 0;

    printf("status 0x%02X: Paper Empty=%s  Select=%s  Fault=%s  -> %s\n", st,
           pe ? "YES (pin 12 high)" : "no", sel ? "yes" : "NO (pin 13 low)", noerr ? "no" : "YES (pin 32 low)",
           (!pe && sel && noerr) ? "looks READY" : "looks NOT READY (adapters may hold data back)");
}

static void Info(int n)
{
    HANDLE h = Open(n);
    BYTE id[1026], st;
    DWORD got = 0;

    wprintf(L"\n[%d] %s\n", n + 1, g_path[n]);
    if (h == INVALID_HANDLE_VALUE) {
        printf("    can't open it (error %lu)%s\n", GetLastError(),
               GetLastError() == ERROR_SHARING_VIOLATION || GetLastError() == ERROR_ACCESS_DENIED ?
               " - a print job may be holding it; clear the queue" : "");
        return;
    }
    if (Ioctl(h, IOCTL_USBPRINT_GET_1284_ID, id, sizeof(id) - 1, &got, 3000) && got > 2) {
        id[got] = 0;
        printf("    printer ID (%lu bytes): %s\n", got, (char *)id + 2);
    } else
        printf("    printer ID: none (error %lu) - the device sends no IEEE 1284 ID\n", GetLastError());
    printf("    ");
    if (Status(h, &st))
        PrintStatus(st);
    else
        printf("status: can't read (error %lu)\n", GetLastError());
    CloseHandle(h);
}

static int Watch(int secs)
{
    HANDLE h;
    BYTE st, last = 0xFF;
    DWORD end = GetTickCount() + secs * 1000;

    if (!g_n || (h = Open(0)) == INVALID_HANDLE_VALUE) {
        printf("can't open cable 1 (error %lu)\n", GetLastError());
        return 1;
    }
    printf("Watching cable 1 for %d s; changes are printed. Switch the laser off/on, open/close the lid,\n"
           "change its panel screen...\n", secs);
    while ((LONG)(end - GetTickCount()) > 0) {
        if (!Status(h, &st)) {
            printf("%6.1f s  can't read status (error %lu)\n", (secs * 1000 - (LONG)(end - GetTickCount())) / 1000.0, GetLastError());
            st = 0xFE;
        } else if (st != last) {
            printf("%6.1f s  ", (secs * 1000 - (LONG)(end - GetTickCount())) / 1000.0);
            PrintStatus(st);
        }
        last = st;
        Sleep(500);
    }
    CloseHandle(h);
    return 0;
}

static int Send(const wchar_t *file, int n)
{
    HANDLE h, f;
    BYTE buf[4096], st;
    DWORD rd, wr, total = 0, size;
    OVERLAPPED ov = { 0 };

    if ((f = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL)) == INVALID_HANDLE_VALUE) {
        wprintf(L"can't open %s (error %lu)\n", file, GetLastError());
        return 1;
    }
    size = GetFileSize(f, NULL);
    if (n < 0 || n >= g_n || (h = Open(n)) == INVALID_HANDLE_VALUE) {
        printf("can't open cable %d (error %lu)\n", n + 1, GetLastError());
        CloseHandle(f);
        return 1;
    }
    printf("before: ");
    if (Status(h, &st)) PrintStatus(st); else printf("can't read status\n");
    wprintf(L"sending %s (%lu bytes) to cable %d...\n", file, size, n + 1);
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    while (ReadFile(f, buf, sizeof(buf), &rd, NULL) && rd) {
        BOOL ok;

        ResetEvent(ov.hEvent);
        wr = 0;
        ok = WriteFile(h, buf, rd, &wr, &ov);
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            if (WaitForSingleObject(ov.hEvent, 10000) == WAIT_OBJECT_0)
                ok = GetOverlappedResult(h, &ov, &wr, FALSE);
            else {
                CancelIo(h);
                GetOverlappedResult(h, &ov, &wr, TRUE);
                total += wr;
                printf("STALLED: the cable took %lu of %lu bytes, then nothing for 10 s.\n", total, size);
                printf("now:    ");
                if (Status(h, &st)) PrintStatus(st); else printf("can't read status\n");
                CloseHandle(h); CloseHandle(f); CloseHandle(ov.hEvent);
                return 2;
            }
        }
        if (!ok) {
            printf("write failed after %lu bytes (error %lu)\n", total, GetLastError());
            CloseHandle(h); CloseHandle(f); CloseHandle(ov.hEvent);
            return 1;
        }
        total += wr;
    }
    printf("sent all %lu bytes.\n", total);
    printf("after:  ");
    if (Status(h, &st)) PrintStatus(st); else printf("can't read status\n");
    CloseHandle(h); CloseHandle(f); CloseHandle(ov.hEvent);
    return 0;
}

int wmain(int argc, wchar_t **argv)
{
    int i;

    Enumerate();
    printf("lptdiag: %d USB printer cable(s) found.\n", g_n);
    if (!g_n) {
        printf("None present: is the cable plugged in, and does Device Manager show \"USB Printing Support\"?\n");
        return 1;
    }
    if (argc >= 2 && !_wcsicmp(argv[1], L"watch"))
        return Watch(argc >= 3 ? _wtoi(argv[2]) : 30);
    if (argc >= 3 && !_wcsicmp(argv[1], L"send"))
        return Send(argv[2], (argc >= 4 ? _wtoi(argv[3]) : 1) - 1);
    if (argc >= 2 && !_wcsicmp(argv[1], L"reset")) {
        int n = (argc >= 3 ? _wtoi(argv[2]) : 1) - 1;
        HANDLE h = (n >= 0 && n < g_n) ? Open(n) : INVALID_HANDLE_VALUE;
        DWORD got;
        if (h == INVALID_HANDLE_VALUE) { printf("can't open cable %d\n", n + 1); return 1; }
        printf("soft reset: %s\n", Ioctl(h, IOCTL_USBPRINT_SOFT_RESET, NULL, 0, &got, 3000) ? "ok" : "failed");
        CloseHandle(h);
        return 0;
    }
    for (i = 0; i < g_n; i++)
        Info(i);
    return 0;
}
