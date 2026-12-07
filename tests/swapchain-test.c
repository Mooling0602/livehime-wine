#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <stdio.h>

int main(void)
{
    IDXGIFactory1 *factory = NULL;
    IDXGIAdapter1 *adapter1 = NULL;
    IDXGIAdapter *adapter = NULL;
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *context = NULL;
    IDXGISwapChain *swapchain = NULL;
    DXGI_SWAP_CHAIN_DESC sd = {0};
    D3D_FEATURE_LEVEL level;
    HWND hwnd;
    HRESULT hr;

    hwnd = CreateWindowA("STATIC", "test", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
    printf("window %p\n", (void *)hwnd);
    hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&factory);
    printf("factory %08lx\n", hr); if (FAILED(hr)) return 1;
    hr = IDXGIFactory1_EnumAdapters1(factory, 0, &adapter1);
    printf("adapter %08lx\n", hr); if (FAILED(hr)) return 1;
    adapter = (IDXGIAdapter *)adapter1;
    hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0,
            D3D11_SDK_VERSION, &device, &level, &context);
    printf("device %08lx level %x\n", hr, level); if (FAILED(hr)) return 1;
    sd.BufferDesc.Width = 64; sd.BufferDesc.Height = 64; sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2; sd.OutputWindow = hwnd; sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    hr = IDXGIFactory1_CreateSwapChain(factory, (IUnknown *)device, &sd, &swapchain);
    printf("CreateSwapChain %08lx\n", hr);
    if (SUCCEEDED(hr)) IDXGISwapChain_Release(swapchain);
    ID3D11DeviceContext_Release(context); ID3D11Device_Release(device);
    IDXGIAdapter1_Release(adapter1); IDXGIFactory1_Release(factory); DestroyWindow(hwnd);
    return 0;
}