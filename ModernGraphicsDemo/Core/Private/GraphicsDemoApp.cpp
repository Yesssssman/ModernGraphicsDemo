#include "pch.h"
#include "Utils.h"
#include "GraphicsDemoApp.h"
#include "MathUtils.h"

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

    // Command Queue
    // 
    // CPU에서 전달받은 GPU 명령을 스케줄링하는 GPU 인터페이스
    // 
    // *핵심*: 고전적인 그래픽스 라이브러리(OpenGL, Direct 9)는 Command Queue라는 개념이 라이브러리에 숨겨져 있었음.
    //         Direct12, Vulkan, Metal과 같은 모던 그래픽스 라이브러리는 Command Queue를 라이브러리가 아닌 애플리케이션단에
    //         노출함. position, texture, color와 같은 Vertex정보를 직접적으로 명시하는 부분과, 이를 Command Queue에 제출하는
    //         부분을 분리함으로써 개발자는 더 많은 GPU 제어권 확보.
    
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

    // # Command Allocator
    // 
    // GPU에 내릴 명령을 **저장**하는 **메모리 풀**을 생성
    // 
    // ## Command Allocator vs Command List (아래 설명 참조)
    // 
    // Command List는 GPU명령을 기록할 수 있게 돕는 인터페이스 (펜)
    // Command Allocator는 GPU명령이 저장되는 메모리 장소 (노트)
    
    // Command Allocator 생성
    ThrowIfFailed(
        m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_commandAllocator))
    );
}

void GraphicsDemoApp::LoadAssets()
{
    // # Root Signature
    // 
    // GPU Shader가 사용할 외부 데이터, 즉 Shader함수의 매개변수 목록.
    // Direct12로 넘어오면서 생긴 새로운 개념이며, Shader의 파라미터(Texture, Uniform 등) 바인딩 비용을 런타임에서
    // 초기화 시점으로 옮긴 것이라고 보면 됨. 드라이버 수준의 Validation도 생략함.
    // 
    // 예를 들면,
    // 
    // ```hlsl
    // Texture2D Albedo;
    // SamplerState LinearSampler;
    // 
    // cbuffer Camera
    // {
    //     float4x4 ViewProj;
    // };
    // ```
    // 
    // Direct11 -> VSSetConstantBuffers(), PSSetShaderResources(), PSSetSamplers(); 런타임마다 호출. 드라이버가 Validation함.
    // Direct12 -> Root Signature 생성 후 GPU는 Shader Binding시 Root Signature를 읽기만 하면 됨. Validation도 생략.
    {
        // Root Signature Descriptor 생성. 
        CD3DX12_ROOT_SIGNATURE_DESC rootSignatureDesc;

        rootSignatureDesc.Init(
            0,          // 파라미터 개수 (0개)
            nullptr,    // 파라미터 없음
            0,          // Sampler 개수 (0개)
            nullptr,    // Sampler 없음
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT
        ); // 즉, 비어있는 Root Signature을 만드는 Descriptor를 초기화함.

        // Root Signature 바이너리 정보
        ComPtr<ID3DBlob> signature;
        // Root Signature 생성 중 error에 대한 바이너리 정보
        ComPtr<ID3DBlob> error;

        // Root Signature Serialization: CPU상의 구조체를 GPU Driver가 이해할 수 있는 Binary로 변환함
        ThrowIfFailed(
            D3D12SerializeRootSignature(&rootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error)
        );

        // Root Signature 생성
        ThrowIfFailed(
            m_device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&m_rootSignature))
        );
    }

    // # PSO (Pipeline State Object)
    // 
    // 렌더링에 필요한 모든 State들의 집합. 
    //
    // Direct11은 필요에 따라 Render상태 변경함
    // 
    // VSSetShader(), PSSetShader(), OMSetBlendState(), ...
    //
    // Direct12는 이러한 상태의 집합을 하나의 Pipeline으로 미리 정의하여 상태 변경에 의한 CPU Call을 최소화
    {
        UINT8* pVertexShaderData = nullptr;
        UINT8* pPixelShaderData = nullptr;
        UINT vertexShaderDataLength = 0;
        UINT pixelShaderDataLength = 0;

        // 컴파일된 쉐이더(.cso) 파일을 읽음. `.cso`파일들은 외부 에셋이 아닌 프로젝트 빌드 시 자동 생성되는 바이너리 파일.
        // 
        // Direct11과의 차이점: Direct11은 프로젝트 런칭 시마다 매번 셰이더를 컴파일하여 로딩 시간이 느림. Direct12는 쉐이더를
        // Binary 파일로 미리 컴파일하여 로딩 시간 단축.

        ThrowIfFailed(
            ReadDataFromFile(GetAssetFullPath(L"shaders_VSMain.cso").c_str(), &pVertexShaderData, &vertexShaderDataLength)
        ); // 버텍스 쉐이더 읽음
        
        ThrowIfFailed(
            ReadDataFromFile(GetAssetFullPath(L"shaders_PSMain.cso").c_str(), &pPixelShaderData, &pixelShaderDataLength)
        ); // 픽셀 쉐이더(OpenGL, Vulkan의 Fragment Shader와 동일) 읽음

        // D3D12_INPUT_ELEMENT_DESC: Vertex를 구성하는 정보에 대한 Descriptor.
        // 
        // Vertex정보를 GPU에 넘길때는 ByteBuffer 배열로 넘김. 예를 들어 삼각형을 그릴 때,
        // 
        // Vertex1:
        // {
        //     position: (0.0F, 1.0F, 0.25F)
        //     color: (0.58F, 0.35F, 0.17F, 1.0F)
        // }
        // Vertex2:
        // {
        //     position: (0.25F, 0.0F, 0.25F)
        //     color: (0.26F, 0.91F, 0.78F, 1.0F)
        // }
        // Vertex3:
        // {
        //     position: (-0.25F, 0.0F, 0.25F)
        //     color: (0.56F, 0.27F, 0.43F, 1.0F)
        // }
        // 
        // 이면,
        // 
        // Vertex Buffer: [0.0F, 1.0F, 0.25F, 0.58F, 0.35F, 0.17F, 1.0F, 0.25F, 0.0F, 0.25F, 0.26F, 0.91F, 0.78F, 1.0F, -0.25F, 0.0F, 0.25F, 0.56F, 0.27F, 0.43F, 1.0F]
        // 
        // 와 같이 직렬화됨.
        // 
        // D3D12_INPUT_ELEMENT_DESC는 해당 버퍼를 어떻게 해석할지에 대해서 명시한 구조체.
        // 
        // 변수 순서별로 나열해서 설명함
        //
        // ## SemanticName
        // hlsl 스크립트에서 사용될 Semantic Name. (직역하면 "의미론적 이름"이며, 유저가 지정한 변수명이라 이해하면 편함.
        // 쉽게말해 `public`, `static`, `void`와 같은 예약어를 유저가 정의하는 것.)
        // 
        // 스크립트에서 CPU에서 인식하는 변수명과 GPU에서 인식하는 변수명을 매핑하며, 여기서는 GPU가 인식하는 이름을 지정함.
        // 
        // ## SemanticIndex
        // 같은 SemanticName을 여러 변수에 사용할 수 있게 해줌. 예를 들어, 멀티텍스처 샘플링을 사용하는 쉐이더(언리얼의 Landscape Mesh처럼)가 있으면,
        // 
        // float2 uv0 : TEXCOORD0;
        // float2 uv1 : TEXCOORD1;
        // float2 uv2 : TEXCOORD2;
        // 
        // 와 같은 식으로 선언 가능.
        // 
        // ## Format
        // 
        // 입력 변수의 포맷. int, float과 같은 변수 형식과 몇 개의 변수를 사용할 것인지와 같은 내용이 포함됨.
        // 
        // 예시:
        // DXGI_FORMAT_R32G32B32_FLOAT: 32bit, 부동소수점 3개. 총 96 bit (== 12 byte)
        // DXGI_FORMAT_R16G16B16A16_FLOAT: 16bit, 부동소수점 4개. 총 64 bit (== 8 byte)
        // DXGI_FORMAT_R32G32B32_UINT: 32bit, Unsigned 정수형 3개. 총 96 bit (== 12 byte)
        // DXGI_FORMAT_R16G16B16A16_FLOAT: 16bit, Unsigned 정수형 4개. 총 64 bit (== 8 byte)
        // 이외에도 더 많은 포맷이 "dxgiformat.h" 파일에 정의됨.
        // 
        // ## InputSlot
        // 
        // Vertex Buffer 번호.
        // 
        // 정점 데이터들을 하나의 Buffer에 넣을 수도, 여러 개의 버퍼에 나눠 넣을수도 있음. Position, Color를 사용하는 Vertex를 나열할때,
        // 
        // (position1, color1, position2, color2, position3, color3, ...) 와 같이 하나의 Buffer에 넣을 수도,
        // (position1, position2, position3, ...) (color1, color2, color3, ...) 와 같이 두 개의 Buffer에 넣을 수도 있음
        // 이는 유저  의해 설정 가능. Input Slot은 이 버퍼의 인덱스를 나타냄.
        // 
        // ## AlignedByteOffset
        // 
        // 해당 정보에 접근하기 위한 Byte단위의 간격
        // 
        // 하나의 버퍼에 여러개의 데이터를 저장한다면 (위의 position, color예시), 각각의 데이터를 unpack하기 위한 Offset을 지정해야 함.
        // 
        // 예를 들어, position, color, uv 데이터가 하나의 버퍼에 저장되어 있고 각각 12, 16, 8 바이트만틈 사용한다면
        // 
        //   ↓position 시작(0 byte)          ↓color 시작(시작 지점에서 12byte만큼 떨어져있음)       ↓uv 시작(시작 지점에서 28byte만큼 떨어져있음)
        // ( position,                       color,                                               uv                                         )
        // 
        // position => 0 byte
        // color    => 12 byte
        // uv       => 28 byte
        // 
        // 가 됨.
        // 
        // ## InputSlotClass
        // 
        // Instancing 정책.
        // 
        // 그전에– Instancing 이란?
        // 
        // 보통 화면에 수백-수천단위로 그려지는 오브젝트들(나무, 파티클)을 하나의 Vertex Buffer에 합쳐넣는 그래픽 기술.
        // Instancing이 없다면, 오브젝트를 그릴 때마다 Draw Call 비용 발생
        // Instancing을 사용하면 단 한번의 Draw Call로 화면에서 볼 수 있는 모든 오브젝트를 그릴 수 있음
        // 
        // 그러면, 항상 Instancing이 해법인가?
        // 
        // No, 화면에 그릴 오브젝트의 개수가 적으면 오히려 비효율적임. 코드 복잡성이 늘어날 뿐 아니라 인스턴스화 하는 비용이
        // Draw Call 비용보다 높을 수 있음.
        // 
        // InputSlotClass는 두개의 옵션만 존재.
        // 
        // - D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA   : 정점을 읽을 때마다 다음 data로 건너뜀.
        // - D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA : 인스턴스를 읽을 때마다 다음 data로 건너뜀.
        // 
        // 예시
        // 
        // 삼각형 10개 인스턴스화, 하나의 삼각형은 Vertex가 3개 존재함.
        // 
        // Vertex Buffer: (position, color)
        // Instance Buffer: (transform1, transform2, ..., transform10)
        // 
        // Vertex Buffer는 "정점 하나가 놓일때"
        // 
        // Instance Buffer는 "인스턴스 하나를 다 그렸을때"
        // 
        // 다음 data로 건너뜀
        // 
        // ## InstanceDataStepRate
        // 
        // 몇 번째 인스턴스마다 다음 데이터로 건너 뛸건지 결정.

        D3D12_INPUT_ELEMENT_DESC inputElementDescs[] =
        {
            {
                "POSITION",                                 // .hlsl의 POSITION에 바인딩됨
                0,                                          // POSITION이라는 입력명을 사용하는 변수 Index. 여기서는 하나밖에 없으므로 0.
                DXGI_FORMAT_R32G32B32_FLOAT,                // 3차원 Position을 나타내므로 부동소수점 3개
                0,                                          // Vertex Buffer 인덱스. 하나의 Vertex Buffer 모든 데이터가 들어가므로 언제나 0임.
                0,                                          // AlignedByteOffset. POSITION은 맨 앞에 오므로 0
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, // Instancing 사용 안 함
                0                                           // Instancing 사용 안하므로 0. (어떤 값이 오든 영향없음.)
            },
            {
                "COLOR",                                    // .hlsl의 COLOR에 바인딩됨
                0,                                          // POSITION이라는 입력명을 사용하는 변수 Index. 여기서는 하나밖에 없으므로 0.
                DXGI_FORMAT_R32G32B32A32_FLOAT,             // RGBA Color를 나타내므로 부동소수점 4개
                0,                                          // Vertex Buffer 인덱스. 하나의 Vertex Buffer 모든 데이터가 들어가므로 언제나 0임.
                12,                                         // AlignedByteOffset. COLOR는 POSITION 다음에 오고 POSITION의 크기가 12 byte이므로 12.
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, // Instancing 사용 안 함.
                0                                           // Instancing 사용 안하므로 0. (어떤 값이 오든 영향없음.)
            }
        };

        // Descriptor를 통해 Pipeline State Sbject (PSO) 생성
        D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};

        // 쉐이더 Input Layout (위에서 생성한 CD3DX12_ROOT_SIGNATURE_DESC)
        psoDesc.InputLayout                     = { inputElementDescs, _countof(inputElementDescs) };

        // 쉐이더 Root Signature (CD3DX12_ROOT_SIGNATURE_DESC로 만들어진 Root Signature 사용)
        psoDesc.pRootSignature                  = m_rootSignature.Get();

        // Vertex Shader
        psoDesc.VS                              = CD3DX12_SHADER_BYTECODE(pVertexShaderData, vertexShaderDataLength);

        // Pixel Shader
        psoDesc.PS                              = CD3DX12_SHADER_BYTECODE(pPixelShaderData, pixelShaderDataLength);
        
        // 래스터라이징 (지오메트리 구조를 화면상의 픽셀로 변환하는 과정) 설정
        psoDesc.RasterizerState                 = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);

        // 블렌딩 모드 (주로 투명한 물체를 그리는데 사용)
        psoDesc.BlendState                      = CD3DX12_BLEND_DESC(D3D12_DEFAULT);

        // # Depth Test
        // 
        // 픽셀의 깊이 정보 (카메라에서 얼마나 멀리 떨어져 있는가)를 저장하여 다음 오브젝트를 그릴 때 픽셀이
        // 현재 깊이 정보보다 멀리 있다면 그리지 않음. Depth Buffer라는 전용 버퍼를 사용함
        // 
        // # Stencil Test
        // 
        // 특정 픽셀의 렌더링 여부를 정할 때 Stencil Buffer라는 전용 버퍼를 통해 픽셀을 그릴지 말지를 결정할 수
        // 있음. 주 사용처로 거울을 그릴때 사용 (Stencil Buffer를 거울 부분만 테스트를 통과하도록 설정하고 거울의
        // 위치에서 그린 화면을 Stencil Buffer를 적용해서 그리면 거울속 반사 효과가 구현됨.)

        psoDesc.DepthStencilState.DepthEnable   = FALSE; // Depth Test 비활성화
        psoDesc.DepthStencilState.StencilEnable = FALSE; // Stencil Test 비활성화

        // # MSAA, Multi-Sample Anti-Aliasing
        //
        // 래스터라이징 시 하나의 픽셀이 감싸는 지역 안에 여러 개의 점을 균등하게 찍어서 그 컬러의 평균 값을 픽셀의
        // 색상으로 결정하는 안티 에일리어싱 기법. 샘플의 갯수가 늘어날수록 부드러운 이미지를 생성할 수 있지만 성능을
        // 많이 사용함

        // MSAA 설정: UINT_MAX로 설정하면 모든 샘플링 허용
        psoDesc.SampleMask                      = UINT_MAX;

        // 현재 파이프라인이 그리는 기본 도형 설정. 점, 선, 삼각형이 존재.
        psoDesc.PrimitiveTopologyType           = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

        // Render Target의 개수. 현재 샘플은 하나만 사용. Deferred Rendering시 여러개의 RenderTarget 사용 가능
        psoDesc.NumRenderTargets                = 1;

        // Render Target 픽셀 포맷. Swap Chain에서 생성한 포맷과 동일해야 함.
        psoDesc.RTVFormats[0]                   = DXGI_FORMAT_R8G8B8A8_UNORM;

        // MSAA 설정: 샘플링 수
        psoDesc.SampleDesc.Count                = 1;

        // PSO 생성
        ThrowIfFailed(
            m_device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_pipelineState))
        );
    }

    // # 커맨드 리스트(Command List)
    // 
    // GPU 명령을 기록해 놓은 버퍼.
    // 
    // Command List는 GPU 명령을 즉시 실행하지 않고 기록만 수행함.
    // 이후 Command Queue의 ExecuteCommandLists()를 통해 GPU에 제출되며, GPU는 Queue에 등록된 순서대로 명령을 실행함.
    // 
    // e.g.
    // 
    // D3D11:
    // 
    // context->IASetVertexBuffers(...); // Vertex Buffer 설정
    // context->VSSetShader(...);        // Vertex 셰이더 설정
    // context->PSSetShader(...);        // Pixel 셰이더 설정
    // context->Draw(...);               // 그리기
    // 
    // 와 같은 함수들은 바로 GPU에 전달됨.
    // 
    // 반면,
    // 
    // D3D12:
    // 
    // commandList->IASetVertexBuffers(...); // Vertex Buffer 설정
    // commandList->SetPipelineState(...);   // Pipeline 상태(PSO) 설정
    // commandList->DrawInstanced(...);      // 그리기
    // 
    // GPU에 즉시 명령이 전달되는게 아닌 "커맨드 리스트" 에 명령들이 기록됨.
    // 
    // 즉 Command List는 애플리케이션에서 GPU 디바이스에 명령을 내릴 수 있는 인터페이스라 볼 수 있음.
    // (실제로는 명령을 내리는 것이 아닌, 명령만 기록하는 것에 가까움.)
    // 
    // ## Command List 모델을 사용해 얻는 이점
    // 
    // 1. CPU => GPU 통신 비용
    // 
    // 애플리케이션에서 GPU에 명령을 내리는 것은 항상 오버헤드가 존재함. 각 명령마다 Validation 비용과 호출 자체로 인한 비용이 존재하기 때문.
    // 
    // Command List는 명령이 기록될 동안은 CPU 내부에서만 계산을 수행하기 때문에 CPU => GPU 통신 비용이 존재하지 않음. 명령 기록이 완료되었을
    // 때 단 한번만의 통신 비용이 발생함.
    // 
    // 부가적으로, D3D12는 Validation 프로세스를 수행하지 않고 프로그래머가 명령한 대로 동작함. 따라서 잘못된 호출로 인해 프로그램이 다운될
    // 가능성이 존재함. 이는 Validation을 제거함으로써 얻는 퍼포먼스를 프로그램의 안정성과 교환했다고 볼 수 있음 (즉 프로그래머의 더 높은
    // 역량이 요구됨.)
    // 
    // 2. Multi-threading
    // 
    // Command List는 여러개 존재할 수 있음. 기존의 그래픽스 라이브러리가 멀티스레딩에 최적화 되지 않은 이유는 CPU -> GPU로 통신하는것이 
    // 결국은 Thread-safe 하지 않기 때문. 하지만 D3D12는 Command List를 여러개 생성하고 각 Command List에 기록될 정보들을 멀티스레딩으로
    // 처리함으로써 렌더링 프로세스를 가속화할수 있게 됨.
    // 
    // 즉 기존 모델이,
    // 
    // ```
    // CPU => Landscape 그려 => Object 그려 => Skybox 그려 (각 단계가 GPU에 명령을 내리고 있음.)
    // ```
    // 
    // 와 같이 동작했다면, D3D12는,
    // 
    // ```
    //     => "Landscape 그려" 기록 =>
    // CPU => "Object 그려" 기록    => GPU에 Command List 전달
    //     => "Skybox 그려" 기록    =>
    // ```
    // 
    // 처럼 병렬로 동작하기 때문에 싱글 스레드 동작 방식보다 효율적임.
    // 
    // 커맨드 리스트 생성
    ThrowIfFailed(
        m_device->CreateCommandList(
            0,                                  // NodeMask: GPU id. GPU가 여러개 있을 때 무엇을 사용할지 결정. 내장(Intel HD), 외장(RTX, Radeon) GPU중 무엇을 사용할 지 결정할때 사용 가능
            D3D12_COMMAND_LIST_TYPE_DIRECT,     // Command List 타입. DIRECT / COMPUTE / COPY 등이 있음. DIRECT는 범용. (모든 명령 기록 가능)
            m_commandAllocator.Get(),           // Command Allocator. 역할이 무엇인지 위에서 설명함.
            m_pipelineState.Get(),              // PSO. 위에서 이미 설명함
            IID_PPV_ARGS(&m_commandList)        // 생성된 Command List를 저장할 out parameter
        )
    );

    // 커맨드 리스트는 생성과 동시에 기록이 가능한 상태가 되므로, 보통 초기화 후에 한 번 닫아줌.
    ThrowIfFailed(
        m_commandList->Close()
    );

    // Vertex Buffer 생성
    {
        // 삼각형의 정점들을 정의한 버퍼
        Vertex triangleVertices[] =
        {
            {
                { 0.0f, 0.25f * m_aspectRatio, 0.0f },    // Vertex 1: location
                { 1.0f, 0.0f, 0.0f, 1.0f }                // Vertex 1: color
            },
            {
                { 0.25f, -0.25f * m_aspectRatio, 0.0f },  // Vertex 2: location
                { 0.0f, 1.0f, 0.0f, 1.0f }                // Vertex 2: color
            },
            {
                { -0.25f, -0.25f * m_aspectRatio, 0.0f }, // Vertex 3: location
                { 0.0f, 0.0f, 1.0f, 1.0f }                // Vertex 3: color
            }
        };

        const UINT vertexBufferSize = sizeof(triangleVertices);

        // # 중요: Heap 개념과 종류
        //
        // Heap이란? GPU가 사용하겠다고 선언한 메모리 영역
        // 모든 리소스(Texture, Vertex Data)는 힙 공간 안에 존재함.
        //
        // ## Heap의 종류
        // - DEFAULT
        // - UPLOAD
        // - READBACK
        // 
        // ### DEFAULT Heap
        // 
        // - 애플리케이션에서 접근 불가. GPU만 접근 가능
        // - GPU의 독립된 메모리인 V-RAM에 존재함
        //
        // ### UPLOAD Heap
        // 
        // - CPU에서 쓰기 가능, GPU에서 읽기 가능
        // - RAM(DDR4, DDR5, ..)에 존재함
        //
        // ### READBACK Heap
        //
        // - GPU에서 쓰기 가능, CPU에서 읽기 가능
        // - V-RAM에 존재
        // - Compute Shader에서 사용됨. GPU의 병렬 처리가 강점인 작업들(예: 물리 시뮬레이션)은 별도로 GPU에서 처리한 후 CPU에게 연산 결과를 돌려주기 위함.
        //
        // ### Marshalling Over
        //
        // 다른 하드웨어에 존재하는 메모리를 읽어들이는 행위. 예를 들어,
        // 
        // ```
        // GPU -> PCIe -> RAM
        // ```
        //
        // GPU가 UPLOAD HEAP을 읽기 위해선 PCIe(그래픽카드 <-> 마더보드 통신용 버스)를 거쳐야 하기 떄문에 Marshal over 발생.
        //
        // 반면 DEFAULT Heap을 읽기 위해선,
        // ```
        // GPU -> V-RAM
        // ```
        //
        // V-RAM은 GPU안에 존재하므로 UPLOAD HEAP보다 빠름. (Marshal over 발생 x)
        //
        // Vertex Data를 UPLOAD HEAP에 저장한 이유: 현재 단계에서는 정점의 갯수가 단 3개뿐이므로 UPLOAD 힙을 사용해도 속도 차이가 크지 않음.
        // 오히려 코드 단순화로 인해 얻는 이점이 더 큼. 만약 렌더링하려는 모델이 수십만개의 Vertex로 이루어져 있다면 속도 차이가 큼.
        ThrowIfFailed(
            // CommittedResource 생성.
            m_device->CreateCommittedResource(
                &CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD), // HEAP TYPE: UPLOAD
                D3D12_HEAP_FLAG_NONE,                             // HEAP 추가 옵션 (일반적으로 NONE으로 설정함)
                &CD3DX12_RESOURCE_DESC::Buffer(vertexBufferSize), // 버퍼 할당 (버퍼 크기를 파라미터로 받음. 텍스처라면 CD3DX12_RESOURCE_DESC::Tex2D 와 같이 사용 가능)
                D3D12_RESOURCE_STATE_GENERIC_READ,                // 리소스 사용 용도. Upload Buffer는 GPU입장에서 읽기 전용이므로 GENERIC_READ로 명시
                (D3D12_CLEAR_VALUE*)nullptr,                      // Clear시 적용될 값. (e.g. RednerTarget이라면 [0, 0, 0, 1] = 검은색 배경, 불투명으로 설정 가능)
                IID_PPV_ARGS(&m_vertexBuffer)                     // 만들어진 Vertex Buffer의 포인터 반환
            )
        );

        // 추가로, CreateCommittedResource은 힙 하나에 하나의 리소스를 할당하는 방식. 힙 하나에 여러개의 리소스를 할당할 수도 있음.
        // 힙, 리소스가 1:1 관계가 아니게 설정하고 싶으면 `CreateHeap()` 혹은 `CreatePlacedResource()`를 호출.

        UINT8* pVertexDataBegin;       // Vertex Buffer 메모리 포인터
        CD3DX12_RANGE readRange(0, 0); // Vertex Buffer는 CPU 입장에서는 쓰기 전용임. 따라서 읽기 범위를 0 ~ 0 (== 아무것도 읽지 않음)으로 정의

        // Map함수: GPU Resource 주소를 CPU공간에 매핑 (pVertexDataBegin)
        ThrowIfFailed(
            m_vertexBuffer->Map(
                0,                        // subresource: Vertex Buffer는 항상 하나. Texture는 Mipmap 존재 때문에 여러개의 subresource 존재 가능
                &readRange,               // readRange: 읽기전용이므로 (0, 0)
                reinterpret_cast<void**>(
                    &pVertexDataBegin
                )                         // ppData: GPU 리소스 포인터를 받을 Out param
            )
        );

        // Memcopy: 얻어온 GPU리소스 주소에 삼각형 정점 정보를 복사함 (CPU -> GPU 쓰기 작업)
        memcpy(pVertexDataBegin, triangleVertices, sizeof(triangleVertices));

        // Unmap함수: 쓰기 작업이 끝나면 매핑 해제 (Optional)
        m_vertexBuffer->Unmap(
            0,      // subresource: 위에서 설명 완료
            nullptr // writtenRange: 
        );

        // GPU에서 리소스를 식별할 View를 초기화함
        m_vertexBufferView.BufferLocation = m_vertexBuffer->GetGPUVirtualAddress(); // GPU가 식별할 수 있는 주소값
        m_vertexBufferView.StrideInBytes  = sizeof(Vertex);                         // Vertex 하나의 크기
        m_vertexBufferView.SizeInBytes    = vertexBufferSize;                       // Vertex 버퍼 전체 크기 (Vertex구조체 크기 x Vertex 개수)
    }

    // # Fence
    // 
    // GPU와 CPU의 작업을 동기화 시켜주는 오브젝트
    // 
    // ## Fence의 필요성
    // 
    // GPU 작업이 언제 끝날지, CPU는 알 수 없음. 만약 CommandList를 GPU가 읽고 실행시키는 중인데
    // CPU가 다음 프레임을 그리기 위해 `m_commandAllocator->Reset()`를 호출하면, GPU는 작업중인
    // 내용이 손실되는 결과를 초래함.

    // Fence 생성 후 GPU에 리소스가 업로드 되기까지 기다림.
    {
        ThrowIfFailed(
            m_device->CreateFence(
                0,                     // 초기 Fence 값. 0은 GPU가 작업 진행 중이라는 뜻이고 1은 작업을 완료했다고 해석함.
                D3D12_FENCE_FLAG_NONE, // Fence 옵션. 다른 프로그램의 그래픽 파이프라인을 참조하지 않는 한(OBS같은 캡쳐 프로그램) D3D12_FENCE_FLAG_NONE이 일반적임.
                IID_PPV_ARGS(&m_fence) // Fence 오브젝트 포인터
            )
        );

        // GPU가 작업을 끝냈다고 알려주는 값. 항상 1임.
        m_fenceValue = 1;

        // Fence 가 완료되었을 때의 콜백을 위한 이벤트 핸들러 생성
        m_fenceEvent = CreateEvent(
            nullptr, // 보안 Attribute
            FALSE,   // 리셋 여부
            FALSE,   // 초기 상태, FALSE == 0, TRUE == 1
            nullptr  // 이벤트 이름 (nullptr: 익명 이벤트)
        );

        if (m_fenceEvent == nullptr)
        {
            // 비정상 종료: Fence 생성 실패
            ThrowIfFailed(HRESULT_FROM_WIN32(GetLastError()));
        }

        // Command list가 실행되길 기다림. Main 루프에서 같은 커맨드 리스트를 재사용할
        // 예정이므로 커맨드 리스트가 성공적으로 Setup되길 기다림
        WaitForPreviousFrame();
    }
}

/**
 * 하나의 프레임을 렌더링 하기 위해 Command List를 채워 넣는 Stage (매 프레임마다 Call되는 함수)
 */
void GraphicsDemoApp::PopulateCommandList()
{
    // Command Allocator에 저장된 명령이 GPU에 의해 모두 실행된 후에 리셋하여야 함
    // 애플리케이션은 Fence를 통해 GPU명령이 모두 실행되는 타이밍을 알아낼 수 있음
    ThrowIfFailed(
        m_commandAllocator->Reset()
    );

    // Command Allocator와 달리 Command List는 `ExecuteCommandList()`가 실행된 후
    // 아무때나 리셋될 수 있음. (여기서는 Command List와 Command Allocator가 1:1 매칭
    // 이므로 Allocator를 리셋할 때 같이 리셋시킴)
    // 
    // Command Allocator에 다시 기록을 시작하기 전 초기화되어야 함.
    ThrowIfFailed(
        m_commandList->Reset(m_commandAllocator.Get(), m_pipelineState.Get())
    );

    // 필수 상태 설정
    
    // Root Signature: Pixel 쉐이더의 in 파라미터
    m_commandList->SetGraphicsRootSignature(m_rootSignature.Get());
    
    // 뷰포트 (해상도 기준)
    m_commandList->RSSetViewports(1, &m_viewport);

    // Scissor Rect: 상자 밖의 영역은 버려짐
    m_commandList->RSSetScissorRects(1, &m_scissorRect);

    // # Resource Barrier
    // 
    // 현재 리소스가 "어떤 용도"로 사용되는지를 추적. 이전 단계의 그래픽스 라이브러리들은 자동으로
    // 추적해 주던 것을 DirectX 12에서는 개발자가 명시해줘야 함. 리소스 사용 용도가 변경되는 시점에는
    // 개발자가 명시적으로 Transition 해주어야 함.
    // 
    // ## 리소스 상태 변경은 단순히 Enum Flag를 변경하는 것이 아니다.
    // 
    // 리소스 상태 변경이 일어나면 GPU에서 내부적으로 많은 행위가 일어남. 이는 이전 상태, 이후 상태에 따라
    // 달라지기도 하므로 리소스의 이전 상태와 이후 상태를 동시에 명시해줘야 하는 이유. 아래 코드도 두 개의
    // 상태를 파라미터로 넘겨주는데 각각 상태 전이 이전, 이후 상태를 나타냄.
    // 
    // `ResourceBarrier()`를 호출하여 현재 프레임 버퍼의 상태를 전이함
    // - PRESENT: 이 렌더 타겟은 화면에 보여지는 중
    // - RENDER_TARGET: 이 렌더 타겟은 GPU가 쓰는중
    // 
    // 다시말해, 화면에 보여주고 있던 Front Buffer를 GPU의 Write 대상인 Back buffer로 끌어옴.
    m_commandList->ResourceBarrier(
        1, // Barrier의 갯수. 한번에 여러개의 Barrier를 처리할 수 있음. DOP의 일환.
        &CD3DX12_RESOURCE_BARRIER::Transition(
            m_renderTargets[m_frameIndex].Get(),
            D3D12_RESOURCE_STATE_PRESENT,
            D3D12_RESOURCE_STATE_RENDER_TARGET
        ) // Barrier 선언. Transition 배리어는 상태를 전환하게 해 줄 수 있는 Barrier.
        // # Barrier의 종류
        // - Transition: 위에서 설명
        // - UAV(Unordered Access View) Barrier: D3D12_RESOURCE_STATE_UNORDERED_ACCESS 상태의 리소스에 대해 읽기/쓰기 순서 보장
        // - Aliasing Barrier: 같은 메모리 영역을 서로 다른 리소스가 재사용 할 때 사용
    );

    // Render Target View의 Handle 생성
    CD3DX12_CPU_DESCRIPTOR_HANDLE rtvHandle(
        m_rtvHeap->GetCPUDescriptorHandleForHeapStart(),
        m_frameIndex,
        m_rtvDescriptorSize
    );
    
    // 렌더 타겟 설정
    m_commandList->OMSetRenderTargets(
		1,              // Render Target Descriptor의 갯수
        &rtvHandle,     // RTV 핸들러
		FALSE,          // Render Target Descriptor가 연속적으로 존재하는지 여부
		nullptr         // Depth Stencil View 핸들러. 현재 샘플에서는 Depth Buffer를 사용하지 않으므로 nullptr
    );

    // 커맨드 기록.
    const FLOAT clearColor[] = { 0.0f, 0.2f, 0.4f, 1.0f };

	// Render Target View를 Clear함. (배경색 지정)
    m_commandList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);

	// Primitive Topology 설정: 삼각형
    m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	
    // Vertex Buffer 설정
    m_commandList->IASetVertexBuffers(0, 1, &m_vertexBufferView);
	
    // Draw Call: 3개의 Vertex를 사용하여 1개의 Instance를 그림
    m_commandList->DrawInstanced(
        3, // Topology가 삼각형 이므로 Vertex 3개 필요
        1, // 인스턴스 1개
		0, // Vertex Buffer의 시작 Offset
		0  // 인스턴스 시작 Offset
    );

	// BackBuffer를 화면에 보여주기 위해 다시 Present 상태로 전환
    m_commandList->ResourceBarrier(
        1,
        &CD3DX12_RESOURCE_BARRIER::Transition(
            m_renderTargets[m_frameIndex].Get(),
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PRESENT
        )
    );

    ThrowIfFailed(m_commandList->Close());
}

void GraphicsDemoApp::WaitForPreviousFrame()
{
    // Fence 오브젝트를 사용하여 GPU의 작업이 끝나길 기다림.
    // 
    // !! GPU 작업이 끝날 때까지 기다리는 것은 최선의 해결책이 아님 !!
    // 상용 엔진은 GPU 작업과 CPU 작업이 동시에 이루어짐
    // 즉, GPU가 Frame 1을 렌더링 하더라도 CPU는 Frame 2에 대한 Update를 준비하고 있을 수 있음.
    // 
    // 현재 샘플에서 GPU작업이 끝나길 기다리는 이유?
    // Command List가 하나뿐임. 그래서 GPU가 작업하는 동안 다음 프레임을 그리기 위해 Command List를
    // Reset하면 GPU 입장에선 작업중인 내용이 날라감.
    //
    // # CPU가 작업을 기다리는 원리
    //
    // Fence 객체는 내부적으로 complete number를 가지고 있음. Command Queue에서 Signal 함수를 호출하면,
    // 인자로 넘긴 Fence객체의 complete number를 +1 하는 작업이 등록됨 이러면 Signal 함수를 호출하기 전까지
    // Command Queue에 등록했던 작업들이 완료된 후 complete number가 카운팅되는 의미를 가지게 됨.

    // 다음 이벤트까지 기다릴 fence 값 저장
    const UINT64 fence = m_fenceValue;

    // Command Queue에 시그널 등록.
    // 현재 Command Queue에 등록된 작업들이 모두 완료되면 fence의 값이 
    ThrowIfFailed(
        m_commandQueue->Signal(m_fence.Get(), fence)
    );
    
    m_fenceValue++;

    // fence 값 검사: Command Queue가 대기 상태가 아니면 signal을 호출한 직후 바로 fence값이
    // 카운팅됨. 그때는 Waiting을 할 필요가 없음.
    if (m_fence->GetCompletedValue() < fence)
    {
        ThrowIfFailed(
            m_fence->SetEventOnCompletion(fence, m_fenceEvent)
        );

        WaitForSingleObject(m_fenceEvent, INFINITE);
    }

    // Swap Chain의 Back Buffer Index를 가져옴
    m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
}

/**
 * Direct3D 12를 지원하는 하드웨어 어댑터를 가져온다, 지원하는 하드웨어가 없을 시 nullptr로 설정됨.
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
    //  ├─ Adapter 0 ( RTX 4070  )
    //  ├─ Adapter 1 ( Intel UHD )
    //  └─ ...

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