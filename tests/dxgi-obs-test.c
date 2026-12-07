#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <stdio.h>

int main(void)
{
    IDXGIFactory1 *factory = NULL;
    IDXGIAdapter1 *adapter = NULL;
    IDXGIOutput *output = NULL;
    IDXGIOutput5 *output5 = NULL;
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *context = NULL;
    IDXGIOutputDuplication *dup = NULL;
    DXGI_OUTDUPL_DESC dd;
    DXGI_FORMAT formats[] = { DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_B8G8R8A8_UNORM };
    D3D_FEATURE_LEVEL level;
    HRESULT hr;
    int ok = 0, timeout = 0, fail = 0, i;

    hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&factory);
    if (FAILED(hr)) { printf("factory %08lx\n", hr); return 1; }
    hr = IDXGIFactory1_EnumAdapters1(factory, 0, &adapter);
    if (FAILED(hr)) { printf("adapter %08lx\n", hr); return 1; }
    hr = IDXGIAdapter1_EnumOutputs(adapter, 0, &output);
    if (FAILED(hr)) { printf("output %08lx\n", hr); return 1; }
    hr = IDXGIOutput_QueryInterface(output, &IID_IDXGIOutput5, (void **)&output5);
    printf("QI Output5: %08lx\n", hr); if (FAILED(hr)) return 1;
    hr = D3D11CreateDevice((IDXGIAdapter *)adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
            &device, &level, &context);
    printf("D3D11CreateDevice: %08lx level %x\n", hr, level); if (FAILED(hr)) return 1;
    hr = IDXGIOutput5_DuplicateOutput1(output5, (IUnknown *)device, 0, 2, formats, &dup);
    printf("DuplicateOutput1: %08lx\n", hr); if (FAILED(hr)) return 1;
    IDXGIOutputDuplication_GetDesc(dup, &dd);
    printf("dupl desc: %ux%u format %u\n", dd.ModeDesc.Width, dd.ModeDesc.Height, dd.ModeDesc.Format);
    for (i = 0; i < 120; i++) {
        DXGI_OUTDUPL_FRAME_INFO info;
        IDXGIResource *res = NULL;
        ID3D11Texture2D *tex = NULL;
        ID3D11Texture2D *copytex = NULL;
        hr = IDXGIOutputDuplication_AcquireNextFrame(dup, 0, &info, &res);
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) { timeout++; Sleep(16); continue; }
        if (FAILED(hr)) { printf("acquire[%d] %08lx\n", i, hr); fail++; break; }
        hr = IDXGIResource_QueryInterface(res, &IID_ID3D11Texture2D, (void **)&tex);
        if (FAILED(hr)) { printf("texture[%d] %08lx\n", i, hr); fail++; }
        else {
            D3D11_TEXTURE2D_DESC td;
            ID3D11Texture2D_GetDesc(tex, &td);
            if (ok == 0) printf("texture: %ux%u format %u\n", td.Width, td.Height, td.Format);
            td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = 0; td.CPUAccessFlags = 0;
            td.MiscFlags = 0; td.MipLevels = 1; td.ArraySize = 1;
            hr = ID3D11Device_CreateTexture2D(device, &td, NULL, &copytex);
            if (FAILED(hr)) printf("copytex[%d] %08lx\n", i, hr);
            else {
                ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)copytex, (ID3D11Resource *)tex);
                ID3D11Texture2D_Release(copytex);
            }
            ok++;
            ID3D11Texture2D_Release(tex);
        }
        IDXGIResource_Release(res);
        IDXGIOutputDuplication_ReleaseFrame(dup);
        Sleep(16);
    }
    printf("frames ok=%d timeout=%d fail=%d\n", ok, timeout, fail);
    IDXGIOutputDuplication_Release(dup);
    ID3D11DeviceContext_Release(context); ID3D11Device_Release(device);
    IDXGIOutput5_Release(output5); IDXGIOutput_Release(output);
    IDXGIAdapter1_Release(adapter); IDXGIFactory1_Release(factory);
    return fail ? 1 : 0;
}