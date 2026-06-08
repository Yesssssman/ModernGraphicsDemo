#include "pch.h"
#include "Utils.h"
#include "GraphicsDemoApp.h"
#include "Math.h"

GraphicsDemoApp::GraphicsDemoApp(UINT width, UINT height, std::wstring name) :
    m_width(width),
    m_height(height),
    m_title(name),
    m_useWarpDevice(false),
    m_frameIndex(0),
    m_viewport(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)),
    m_scissorRect(0, 0, static_cast<LONG>(width), static_cast<LONG>(height)),
    m_rtvDescriptorSize(0)
{
    // 에셋 파일 Root Path를 가져와서 저장
    WCHAR assetsPath[512];
    GetAssetsPath(assetsPath, _countof(assetsPath));
    m_assetsPath = assetsPath;

    // 화면 종횡비 계산
    m_aspectRatio = static_cast<float>(width) / static_cast<float>(height);
}

GraphicsDemoApp::~GraphicsDemoApp()
{
}

void GraphicsDemoApp::Init()
{
    InitializeRenderingObjects();
    LoadAssets();
}

void GraphicsDemoApp::Update()
{
    // Currently emtpy.
}

void GraphicsDemoApp::Render()
{
    // Record all the commands we need to render the scene into the command list.
    PopulateCommandList();

    // Execute the command list.
    ID3D12CommandList* ppCommandLists[] = { m_commandList.Get() };
    m_commandQueue->ExecuteCommandLists(_countof(ppCommandLists), ppCommandLists);

    // Present the frame.
    ThrowIfFailed(m_swapChain->Present(1, 0));

    WaitForPreviousFrame();
}

void GraphicsDemoApp::Destroy()
{
    // Ensure that the GPU is no longer referencing resources that are about to be
    // cleaned up by the destructor.
    WaitForPreviousFrame();

    CloseHandle(m_fenceEvent);
}

void GraphicsDemoApp::OnKeyDown(UINT8 key)
{

}

void GraphicsDemoApp::OnKeyRelease(UINT8 key)
{

}

/** 에셋 상대경로를 절대경로 변환 */
std::wstring GraphicsDemoApp::GetAssetFullPath(LPCWSTR assetName)
{
    return m_assetsPath + assetName;
}

void GraphicsDemoApp::InitializeRenderingObjects()
{
    UINT dxgiFactoryFlags = 0;

#if defined(_DEBUG)
    // Debug Layer 활성화. 개발에선 키고 상용으로 사용시 끔. (디버깅에 따른 추가 오버헤드 발생)
    {
        ComPtr<ID3D12Debug> debugController;

        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController))))
        {
            // Debug Layer 활성화
            debugController->EnableDebugLayer();

            // Debug Layer 비트 활성화
            dxgiFactoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
        }
    }
#endif

    ComPtr<IDXGIFactory4> factory;
    // IDXGIFactory4 Factory 생성. 실패 시 에러
    // IDXGIFactory4 Factory는 Windows의 GPU 관리자
    ThrowIfFailed(
        CreateDXGIFactory2(dxgiFactoryFlags, IID_PPV_ARGS(&factory))
    );

    // GPU Device 생성.
    // 
    // Device는 GPU자체를 의미하기보단, GPU와 대화할 수 있는 인터페이스.
    // 
    // Warp Device == Soft Adapter
    // SoftAdapter는 CPU에 가상으로 돌아가는 GPU
    if (m_useWarpDevice)
    {
        ComPtr<IDXGIAdapter> warpAdapter;

        // Warp Adapter열거 후 `warpAdapter`에 가져옴. 실패 시 에러
        ThrowIfFailed(
            factory->EnumWarpAdapter(IID_PPV_ARGS(&warpAdapter))
        );

        // Device생성. 실패 시 에러
        ThrowIfFailed(
            D3D12CreateDevice(
                warpAdapter.Get(),
                D3D_FEATURE_LEVEL_11_0,
                IID_PPV_ARGS(&m_device)
            )
        );
    }
    else
    {
        ComPtr<IDXGIAdapter1> hardwareAdapter;

        // Hardware Adapter 가져오기
        GetHardwareAdapter(factory.Get(), &hardwareAdapter);

        // Device생성, 실패 시 에러
        ThrowIfFailed(
            D3D12CreateDevice(
                hardwareAdapter.Get(),
                D3D_FEATURE_LEVEL_11_0,
                IID_PPV_ARGS(&m_device)
            )
        );
    }

    // Command Queue 생성
    // 
    // *핵심*: 고전적인 그래픽스 라이브러리(OpenGL, Pre Direct3D 12)와 다르게 현대의 그래픽스 라이브러리들은
    //         개발자가 GPU를 명시적으로 제어할 수 있도록 GPU의 Queue모델을 노출함.
    //         이전 단계의 그래픽스는 명령 Quque가 고정되어 있어 개발자가 최적화 할 수 있는 부분이 적었음.
    
    // Command Queue 생성을 위한 Descriptor.
    D3D12_COMMAND_QUEUE_DESC queueDesc = {};
    queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    queueDesc.Type  = D3D12_COMMAND_LIST_TYPE_DIRECT;

    ThrowIfFailed(
        // Command Queue를 생성함
        m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_commandQueue))
    );

    // Swap Chain 생성
    //
    // *핵심*: Front Buffer와 Back Buffer, Front Buffer는 모니터가 읽고 있는 버퍼 (화면에 나타나는 픽셀 컬러)
    //         Back Buffer는 GPU가 쓰고 있는 버퍼
    // 
    //         둘을 왜 구분하나?
    //         모니터에 출력되고 있는 이미지와 GPU가 쓰고 있는 이미지가 동일하다면 화면에 보이는 이미지가 찢어지는
    //         Tearing 현상이 발생. 이는 1프레임 이전 이미지와 현재 프레임 이미지가 혼재되어 있기 때문.
    // 
    //         이를 해결하기 위해 Back Buffer라는 개념이 도입됨. 모니터는 Front Buffer의 내용을 읽어 화면에 출력하고,
    //         그 동안 GPU는 Back Buffer에 다음 프레임을 미리 그릴 수 있음.
    // 
    //         모니터가 Front Buffer를 다 읽어 화면에 출력했고, 다음 프레임이 준비된 상태라면 두 버퍼를 전환(Swap)하여
    //         다음 프레임을 그릴 수 있음. 이 프로세스를 Swap Chain이라고 부름.
    //
    //         이전 단계의 그래픽스 라이브러리에서도 개발자가 제어할 수 있던 기능임, 다만 Vulkan, Direct12 등 현대 그래픽스
    //         라이브러리는 더 낮은 추상 수준 제공. (Back Buffer 개수, Swap 타이밍)

    // Swap Chain Descriptor 생성
    DXGI_SWAP_CHAIN_DESC1 swapChainDesc = {};

    // Back Buffer 개수. 많으면 GPU가 다음 버퍼를 그리기 위해 대기해야 할 시간이 줄지만, 단점으로 입력 지연과 VRAM사용량이 증가함.
    swapChainDesc.BufferCount      = BackBufferCount;

    // Back Buffer들의 너비
    swapChainDesc.Width            = m_width;

    // Back Buffer들의 높이
    swapChainDesc.Height           = m_height;

    // 픽셀 데이터 저장 형식
    // DXGI_FORMAT_R8G8B8A8_UNORM: RGBA에 8 bit 씩(0 ~ 255까지 표현가능), 셰이더에서 Unsigned Normalized (0.0 ~ 1.0)로 정규화
    // 이외에도 데이터 저장 형식 매우 많음 (이름에서 그 형태 유추 가능, 원하면 코드 추적(F12)해서 지원하는 형식 종류 확인)
    swapChainDesc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;

    // 버퍼의 사용 목적 명시
    // 
    // 왜 `DXGI_USAGE_BACK_BUFFER`(백버퍼)가 아닌가?
    // `CreateSwapChainForHwnd()` 함수를 호출하면 이 버퍼들이 Back Buffer인 것이 보장됨, 굳이 명시적으로
    // 비트 플래그를 삽입할 필요 없음.
    // 
    // 다만 `DXGI_USAGE_RENDER_TARGET_OUTPUT`은 이 버퍼가 GPU에 의한 쓰기가 가능함을 알려줌. 이것이 명시되지
    // 않으면 GPU는 `DXGI_USAGE_SHADER_INPUT`(읽기 전용)인지 쓰기용인지 판단할 수 없음.
    swapChainDesc.BufferUsage      = DXGI_USAGE_RENDER_TARGET_OUTPUT;

    // Swap 방법 명시
    // 
    // 고전적인 그래픽스는 버퍼 Swap을 위해서 복사하는 방식을 사용, 이는 각 픽셀에 대한 읽기/쓰기
    // 연산이 필요해서 느렸음.
    // 
    // FLIP 방식을 사용하면 버퍼의 포인터만 변경하기 때문에 읽기/쓰기 연산이 스킵 가능. (Microsoft 권장 설정, 비 FLIP 방식은 거의 사용되지 않음)
    // 
    // DISCARD는 Flip후 기존의 Back Buffer내용을 유지할 필요가 없음을 명시
    swapChainDesc.SwapEffect       = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    // MSAA(Multisample Anti-Aliasing) 설정
    swapChainDesc.SampleDesc.Count = 1;

    // 실무에서 자주 조정하는 설정: BufferCount, Format, SampleDesc.Count

    ComPtr<IDXGISwapChain1> swapChain;
    ThrowIfFailed(
        factory->CreateSwapChainForHwnd(
            m_commandQueue.Get(), // Command Queue를 전달하여 Swap Chain시 GPU가 아직 Back Buffer에 그리고 있는지 확인
            WinApp::GetHwnd(),
            &swapChainDesc,
            nullptr,
            nullptr,
            &swapChain
        )
    );

    // ComPtr#As: 인터페이스 업캐스팅 (IDXGISwapChain1 -> IDXGISwapChain3). 실패시 에러
    ThrowIfFailed(swapChain.As(&m_swapChain));

    // GPU가 현재 사용중인 Back Buffer의 Index 명시
    m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();

    // 전체 화면 비활성화 (Alt+Enter)
    ThrowIfFailed(factory->MakeWindowAssociation(WinApp::GetHwnd(), DXGI_MWA_NO_ALT_ENTER));

    // Descriptor (설명자)
    // 
    // GPU가 Resource를 접근하기 위해 사용하는 참조 정보
    // 
    // 고전적인 그래픽스 라이브러리는 드라이버가 Resource의 용도를 렌더링 할 때마다 체크함.
    // 
    // Direct3D 12에서는 개발자가 Descriptor에 미리 정의하여 GPU가 참조하도록 함. 체크
    // 오버헤드가 줄지만 Descriptor와 실제 사용 케이스가 맞지 않을 경우 렌더링 오류가 발생할 수 있음.

    // Descriptor heaps 생성. (여러개의 Descriptor를 저장하는 배열)
    {
        // Descriptor Heap의 Descriptor생성. Descriptor Heap 생성시 사용됨.
        D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc = {};

        // Descriptor 개수 (Back Buffer 개수만큼 생성해서 각 Back Buffer마다 1:1로 바인딩)
        rtvHeapDesc.NumDescriptors = BackBufferCount;

        // 이 Heap이 RTV(Render Target View)들의 Descriptor로 사용될 것이라고 명시함
        rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;

        // 이 Descript Heap이 GPU에 의해 직접 참조될 수 있는지 명시함
        // NONE으로 설정; Render Target은 Shader에서 참조할 필요 없음, Command Queue에 렌더링 할 Buffer가 기록되어있음.
        rtvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;

        // Descriptor Heap 생성. 실패 시 오류 (Descriptor Heap을 생성한 것이고 Descriptor는 아직 없음)
        ThrowIfFailed(
            m_device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&m_rtvHeap))
        );

        // Descriptor 하나의 크기 저장. GPU 벤더(NVIDIA, AMD, Intel)마다 Descriptor 크기가 다르기 때문에 명시적으로 저장.
        // 나중에 다음 Descriptor의 메모리 위치를 찾는 Offset 용도로 사용됨
        m_rtvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    }

    // Descriptor 생성. (위에서는 Heap을 생성했고, 여기서는 각 배열에 들어갈 실제 Descriptor객체를 생성함)
    {
        // Descriptor Heap의 첫 번째 주소를 가져옴
        CD3DX12_CPU_DESCRIPTOR_HANDLE rtvHandle(m_rtvHeap->GetCPUDescriptorHandleForHeapStart());

        // Create a RTV for each frame.
        for (UINT n = 0; n < BackBufferCount; n++)
        {
            // 렌더 타겟 배열에 각 Swap Chain에 존재하는 버퍼를 바인딩. 실패 시 오류.
            ThrowIfFailed(
                m_swapChain->GetBuffer(n, IID_PPV_ARGS(&m_renderTargets[n]))
            );

            // RTV(Render Target View) 생성. (Render Target View는 Descriptor의 종류중 하나)
            // `rtvHandle`을 파라미터로 건네므로 현재 가르키고 있는 Descriptor Heap의 위치에 Descriptor를 생성함 
            m_device->CreateRenderTargetView(m_renderTargets[n].Get(), nullptr, rtvHandle);

            // `rtvHandle`이 가르키는 Descriptor Heap의 포인터를, 아까 미리 구한 `m_rtvDescriptorSize`만큼 증가함.
            // 이러면 다음 Descriptor Heap의 다음 Descriptor가 생성될 메모리 위치를 가르킴.
            rtvHandle.Offset(1, m_rtvDescriptorSize);
        }
    }

    // Command Allocator 생성
    ThrowIfFailed(
        m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_commandAllocator))
    );
}

void GraphicsDemoApp::LoadAssets()
{
    // Create an empty root signature.
    {
        CD3DX12_ROOT_SIGNATURE_DESC rootSignatureDesc;
        rootSignatureDesc.Init(0, nullptr, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT);

        ComPtr<ID3DBlob> signature;
        ComPtr<ID3DBlob> error;
        ThrowIfFailed(D3D12SerializeRootSignature(&rootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error));
        ThrowIfFailed(m_device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&m_rootSignature)));
    }

    // Create the pipeline state, which includes compiling and loading shaders.
    {
        UINT8* pVertexShaderData = nullptr;
        UINT8* pPixelShaderData = nullptr;
        UINT vertexShaderDataLength = 0;
        UINT pixelShaderDataLength = 0;

        ThrowIfFailed(ReadDataFromFile(GetAssetFullPath(L"shaders_VSMain.cso").c_str(), &pVertexShaderData, &vertexShaderDataLength));
        ThrowIfFailed(ReadDataFromFile(GetAssetFullPath(L"shaders_PSMain.cso").c_str(), &pPixelShaderData, &pixelShaderDataLength));

        // Define the vertex input layout.
        D3D12_INPUT_ELEMENT_DESC inputElementDescs[] =
        {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
        };

        // Describe and create the graphics pipeline state object (PSO).
        D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
        psoDesc.InputLayout = { inputElementDescs, _countof(inputElementDescs) };
        psoDesc.pRootSignature = m_rootSignature.Get();
        psoDesc.VS = CD3DX12_SHADER_BYTECODE(pVertexShaderData, vertexShaderDataLength);
        psoDesc.PS = CD3DX12_SHADER_BYTECODE(pPixelShaderData, pixelShaderDataLength);
        psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        psoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        psoDesc.DepthStencilState.DepthEnable = FALSE;
        psoDesc.DepthStencilState.StencilEnable = FALSE;
        psoDesc.SampleMask = UINT_MAX;
        psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        psoDesc.NumRenderTargets = 1;
        psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        psoDesc.SampleDesc.Count = 1;
        ThrowIfFailed(m_device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_pipelineState)));
    }

    // Create the command list.
    ThrowIfFailed(m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_commandAllocator.Get(), m_pipelineState.Get(), IID_PPV_ARGS(&m_commandList)));

    // Command lists are created in the recording state, but there is nothing
    // to record yet. The main loop expects it to be closed, so close it now.
    ThrowIfFailed(m_commandList->Close());

    // Create the vertex buffer.
    {
        // Define the geometry for a triangle.
        Vertex triangleVertices[] =
        {
            { { 0.0f, 0.25f * m_aspectRatio, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f } },
            { { 0.25f, -0.25f * m_aspectRatio, 0.0f }, { 0.0f, 1.0f, 0.0f, 1.0f } },
            { { -0.25f, -0.25f * m_aspectRatio, 0.0f }, { 0.0f, 0.0f, 1.0f, 1.0f } }
        };

        const UINT vertexBufferSize = sizeof(triangleVertices);

        // Note: using upload heaps to transfer static data like vert buffers is not 
        // recommended. Every time the GPU needs it, the upload heap will be marshalled 
        // over. Please read up on Default Heap usage. An upload heap is used here for 
        // code simplicity and because there are very few verts to actually transfer.
        ThrowIfFailed(m_device->CreateCommittedResource(
            &CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD),
            D3D12_HEAP_FLAG_NONE,
            &CD3DX12_RESOURCE_DESC::Buffer(vertexBufferSize),
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(&m_vertexBuffer)));

        // Copy the triangle data to the vertex buffer.
        UINT8* pVertexDataBegin;
        CD3DX12_RANGE readRange(0, 0);        // We do not intend to read from this resource on the CPU.
        ThrowIfFailed(m_vertexBuffer->Map(0, &readRange, reinterpret_cast<void**>(&pVertexDataBegin)));
        memcpy(pVertexDataBegin, triangleVertices, sizeof(triangleVertices));
        m_vertexBuffer->Unmap(0, nullptr);

        // Initialize the vertex buffer view.
        m_vertexBufferView.BufferLocation = m_vertexBuffer->GetGPUVirtualAddress();
        m_vertexBufferView.StrideInBytes = sizeof(Vertex);
        m_vertexBufferView.SizeInBytes = vertexBufferSize;
    }

    // Create synchronization objects and wait until assets have been uploaded to the GPU.
    {
        ThrowIfFailed(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)));
        m_fenceValue = 1;

        // Create an event handle to use for frame synchronization.
        m_fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
        if (m_fenceEvent == nullptr)
        {
            ThrowIfFailed(HRESULT_FROM_WIN32(GetLastError()));
        }

        // Wait for the command list to execute; we are reusing the same command 
        // list in our main loop but for now, we just want to wait for setup to 
        // complete before continuing.
        WaitForPreviousFrame();
    }
}

void GraphicsDemoApp::PopulateCommandList()
{
    // Command list allocators can only be reset when the associated 
    // command lists have finished execution on the GPU; apps should use 
    // fences to determine GPU execution progress.
    ThrowIfFailed(m_commandAllocator->Reset());

    // However, when ExecuteCommandList() is called on a particular command 
    // list, that command list can then be reset at any time and must be before 
    // re-recording.
    ThrowIfFailed(m_commandList->Reset(m_commandAllocator.Get(), m_pipelineState.Get()));

    // Set necessary state.
    m_commandList->SetGraphicsRootSignature(m_rootSignature.Get());
    m_commandList->RSSetViewports(1, &m_viewport);
    m_commandList->RSSetScissorRects(1, &m_scissorRect);

    // Indicate that the back buffer will be used as a render target.
    m_commandList->ResourceBarrier(1, &CD3DX12_RESOURCE_BARRIER::Transition(m_renderTargets[m_frameIndex].Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET));

    CD3DX12_CPU_DESCRIPTOR_HANDLE rtvHandle(m_rtvHeap->GetCPUDescriptorHandleForHeapStart(), m_frameIndex, m_rtvDescriptorSize);
    m_commandList->OMSetRenderTargets(1, &rtvHandle, FALSE, nullptr);

    // Record commands.
    const float clearColor[] = { 0.0f, 0.2f, 0.4f, 1.0f };
    m_commandList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
    m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_commandList->IASetVertexBuffers(0, 1, &m_vertexBufferView);
    m_commandList->DrawInstanced(3, 1, 0, 0);

    // Indicate that the back buffer will now be used to present.
    m_commandList->ResourceBarrier(1, &CD3DX12_RESOURCE_BARRIER::Transition(m_renderTargets[m_frameIndex].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT));

    ThrowIfFailed(m_commandList->Close());
}

void GraphicsDemoApp::WaitForPreviousFrame()
{
    // WAITING FOR THE FRAME TO COMPLETE BEFORE CONTINUING IS NOT BEST PRACTICE.
    // This is code implemented as such for simplicity. The D3D12HelloFrameBuffering
    // sample illustrates how to use fences for efficient resource usage and to
    // maximize GPU utilization.

    // Signal and increment the fence value.
    const UINT64 fence = m_fenceValue;
    ThrowIfFailed(m_commandQueue->Signal(m_fence.Get(), fence));
    m_fenceValue++;

    // Wait until the previous frame is finished.
    if (m_fence->GetCompletedValue() < fence)
    {
        ThrowIfFailed(m_fence->SetEventOnCompletion(fence, m_fenceEvent));
        WaitForSingleObject(m_fenceEvent, INFINITE);
    }

    m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
}

_Use_decl_annotations_
void GraphicsDemoApp::ParseCommandLineArgs(WCHAR* argv[], int argc)
{
    for (int i = 1; i < argc; ++i)
    {
        if (_wcsnicmp(argv[i], L"-warp", wcslen(argv[i])) == 0 ||
            _wcsnicmp(argv[i], L"/warp", wcslen(argv[i])) == 0)
        {
            m_useWarpDevice = true;
            m_title = m_title + L" (WARP)";
        }
    }
}

/**
 * Direct3D 12를 지원하는 하드웨어 어댑터를 가져온다, 지원하는 하드웨어가 없을 시 ppAdapter = nullptr 반환
 *
 * @param requestHighPerformanceAdapter true일때 어댑터를 성능 순서로 정렬
 */
_Use_decl_annotations_
void GraphicsDemoApp::GetHardwareAdapter(
    IDXGIFactory1* pFactory,
    IDXGIAdapter1** ppAdapter,
    bool requestHighPerformanceAdapter
) {
    *ppAdapter = nullptr;

    // IDXGIAdapter1: ppAdapter에 반환할 GPU Adapter를 임시로 저장할 지역변수
    // 
    // IDXGIFactory: 접근 가능한 GPU Adapter 정보를 열거할 수 있는 객체
    // 
    // e.g.
    //  ├── Adapter 0 ( RTX 4070  )
    //  ├── Adapter 1 ( Intel UHD )
    //  └── ...

    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<IDXGIFactory6> factory6;

    if (SUCCEEDED(pFactory->QueryInterface(IID_PPV_ARGS(&factory6))))
    {
        for (
            UINT adapterIndex = 0;
            SUCCEEDED(
                factory6->EnumAdapterByGpuPreference(
                    adapterIndex,
                    requestHighPerformanceAdapter == true
                        ? DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE
                        : DXGI_GPU_PREFERENCE_UNSPECIFIED,      // Preference 설정
                    IID_PPV_ARGS(&adapter)
                )
            );
            ++adapterIndex
        ) {
            // GPU 정보를 담은 Descriptor 구조체 반환
            DXGI_ADAPTER_DESC1 desc;
            adapter->GetDesc1(&desc);

            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
            {
                // Software Adapter는 CPU로 그래픽 연산을 수행하는 가상의 Renderer
                // Hardware Adapter는 실물로 존재하는 GPU (RTX, Radeon)
                // 
                // Software Adapter일 경우 스킵, Hardware Adapter만 반환함.
                continue;
            }

            // 반환된 Adapter가 Direct12 를 지원하는지 확인
            // 마지막 parameter를 nullptr로 지정하여 지원 여부만 체크함.
            if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, _uuidof(ID3D12Device), nullptr)))
            {
                break;
            }
        }
    }

    // 윈도우가 IDXGIFactory6를 지원하지 않거나 `EnumAdapterByGpuPreference` 사용에 실패한 경우
    // (대부분의 최신 Windows 버전은 위 단계에서 성공함)
    if (adapter.Get() == nullptr)
    {
        // EnumAdapters1를 사용하여 GPU Adapter를 열거함 (Preference 지원하지 않음)
        for (UINT adapterIndex = 0; SUCCEEDED(pFactory->EnumAdapters1(adapterIndex, &adapter)); ++adapterIndex)
        {
            /* 위의 for문 반복 */
            DXGI_ADAPTER_DESC1 desc;
            adapter->GetDesc1(&desc);

            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
            {
                continue;
            }

            if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, _uuidof(ID3D12Device), nullptr)))
            {
                break;
            }
            /* 위의 for문 반복 */
        }
    }

    // ComPtr Detach (`ComPtr`는 소멸되므로 인자로 받은 `ppAdapter`에 검색한 어댑터를 할당함)
    // `Detach()`가 아닌 `Get()` 호출시 소멸자에 의해 IDXGIAdapter1가 자동으로 소멸됨
    *ppAdapter = adapter.Detach();
}