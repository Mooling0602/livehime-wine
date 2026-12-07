#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <stdio.h>

static void save_bmp(const char *path, int w, int h, const void *bits, int stride)
{
    BITMAPFILEHEADER fh = {0};
    BITMAPINFOHEADER ih = {0};
    DWORD size = (DWORD)w * h * 4, written;
    HANDLE f;
    fh.bfType = 0x4d42;
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = fh.bfOffBits + size;
    ih.biSize = sizeof(ih);
    ih.biWidth = w;
    ih.biHeight = -h;
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    ih.biCompression = BI_RGB;
    ih.biSizeImage = size;
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    WriteFile(f, &fh, sizeof(fh), &written, NULL);
    WriteFile(f, &ih, sizeof(ih), &written, NULL);
    for (int y = 0; y < h; ++y)
        WriteFile(f, (const BYTE *)bits + (SIZE_T)y * stride, w * 4, &written, NULL);
    CloseHandle(f);
    printf("saved %s (%dx%d)\n", path, w, h);
}

int main(void)
{
    IDXGIFactory1 *factory = NULL;
    IDXGIAdapter1 *adapter1 = NULL;
    IDXGIAdapter *adapter = NULL;
    IDXGIOutput *output = NULL;
    IDXGIOutput1 *output1 = NULL;
    IDXGIOutputDuplication *dupl = NULL;
    IDXGIResource *resource = NULL;
    ID3D11Texture2D *texture = NULL, *staging = NULL;
    D3D11_TEXTURE2D_DESC tdesc;
    D3D11_MAPPED_SUBRESOURCE mapped;
    DXGI_OUTDUPL_FRAME_INFO info;
    DXGI_OUTDUPL_DESC ddesc;
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *context = NULL;
    DXGI_OUTPUT_DESC od;
    D3D_FEATURE_LEVEL level;
    HRESULT hr;

    hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&factory);
    printf("CreateDXGIFactory1: %08lx\n", hr);
    if (FAILED(hr)) return 1;
    hr = IDXGIFactory1_EnumAdapters1(factory, 0, &adapter1);
    printf("EnumAdapters1: %08lx\n", hr);
    if (FAILED(hr)) return 1;
    adapter = (IDXGIAdapter *)adapter1;
    hr = IDXGIAdapter1_EnumOutputs(adapter1, 0, &output);
    printf("EnumOutputs: %08lx\n", hr);
    if (FAILED(hr)) return 1;
    hr = IDXGIOutput_GetDesc(output, &od);
    printf("output desc: %08lx %ld,%ld-%ld,%ld rotation %u attach %d\n", hr,
            od.DesktopCoordinates.left, od.DesktopCoordinates.top,
            od.DesktopCoordinates.right, od.DesktopCoordinates.bottom, od.Rotation, od.AttachedToDesktop);
    hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0,
            D3D11_SDK_VERSION, &device, &level, &context);
    printf("D3D11CreateDevice(adapter): %08lx\n", hr);
    if (FAILED(hr))
    {
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0,
                D3D11_SDK_VERSION, &device, &level, &context);
        printf("D3D11CreateDevice(NULL): %08lx\n", hr);
        if (FAILED(hr)) return 1;
    }
    hr = IDXGIOutput_QueryInterface(output, &IID_IDXGIOutput1, (void **)&output1);
    printf("Query IDXGIOutput1: %08lx\n", hr);
    if (FAILED(hr)) return 1;
    hr = IDXGIOutput1_DuplicateOutput(output1, (IUnknown *)device, &dupl);
    printf("DuplicateOutput: %08lx\n", hr);
    if (FAILED(hr)) return 1;
    IDXGIOutputDuplication_GetDesc(dupl, &ddesc);
    printf("dupl desc: %ux%u format %u\n", ddesc.ModeDesc.Width, ddesc.ModeDesc.Height, ddesc.ModeDesc.Format);
    hr = IDXGIOutputDuplication_AcquireNextFrame(dupl, 2000, &info, &resource);
    printf("AcquireNextFrame: %08lx accumulated %u\n", hr, info.AccumulatedFrames);
    if (FAILED(hr)) return 1;
    hr = IDXGIResource_QueryInterface(resource, &IID_ID3D11Texture2D, (void **)&texture);
    printf("Query texture: %08lx\n", hr);
    if (FAILED(hr)) return 1;
    ID3D11Texture2D_GetDesc(texture, &tdesc);
    printf("texture: %ux%u format %u\n", tdesc.Width, tdesc.Height, tdesc.Format);
    tdesc.Usage = D3D11_USAGE_STAGING;
    tdesc.BindFlags = 0;
    tdesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    tdesc.MiscFlags = 0;
    hr = ID3D11Device_CreateTexture2D(device, &tdesc, NULL, &staging);
    printf("Create staging: %08lx\n", hr);
    if (FAILED(hr)) return 1;
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)staging, (ID3D11Resource *)texture);
    hr = ID3D11DeviceContext_Map(context, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &mapped);
    printf("Map: %08lx rowpitch %u\n", hr, mapped.RowPitch);
    if (SUCCEEDED(hr))
    {
        save_bmp("Z:\\tmp\\dxgi-factory.bmp", tdesc.Width, tdesc.Height, mapped.pData, mapped.RowPitch);
        ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)staging, 0);
    }
    IDXGIOutputDuplication_ReleaseFrame(dupl);
    ID3D11Texture2D_Release(staging);
    ID3D11Texture2D_Release(texture);
    IDXGIResource_Release(resource);
    IDXGIOutputDuplication_Release(dupl);
    IDXGIOutput1_Release(output1);
    IDXGIOutput_Release(output);
    IDXGIAdapter1_Release(adapter1);
    IDXGIAdapter_Release(adapter);
    IDXGIFactory1_Release(factory);
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(device);
    return 0;
}