#define COBJMACROS
#include <windows.h>
#include <dxgi1_2.h>
#include <stdio.h>

static BOOL CALLBACK monitor_proc(HMONITOR mon, HDC dc, LPRECT r, LPARAM data)
{
    (void)dc; (void)data;
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoA(mon, &mi);
    printf("enum monitor %p rect %ld,%ld-%ld,%ld\n", (void *)mon,
            mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom);
    return TRUE;
}

int main(void)
{
    IDXGIFactory1 *factory;
    IDXGIAdapter1 *adapter;
    IDXGIOutput *output;
    DXGI_OUTPUT_DESC od;
    HRESULT hr;
    printf("desktop %dx%d\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    EnumDisplayMonitors(NULL, NULL, monitor_proc, 0);
    hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&factory);
    if (FAILED(hr)) { printf("factory %08lx\n", hr); return 1; }
    hr = IDXGIFactory1_EnumAdapters1(factory, 0, &adapter);
    if (FAILED(hr)) { printf("adapter %08lx\n", hr); return 1; }
    hr = IDXGIAdapter1_EnumOutputs(adapter, 0, &output);
    if (FAILED(hr)) { printf("output %08lx\n", hr); return 1; }
    hr = IDXGIOutput_GetDesc(output, &od);
    printf("dxgi %08lx monitor %p rect %ld,%ld-%ld,%ld attached %d\n", hr, (void *)od.Monitor,
            od.DesktopCoordinates.left, od.DesktopCoordinates.top,
            od.DesktopCoordinates.right, od.DesktopCoordinates.bottom, od.AttachedToDesktop);
    IDXGIOutput_Release(output); IDXGIAdapter1_Release(adapter); IDXGIFactory1_Release(factory);
    return 0;
}