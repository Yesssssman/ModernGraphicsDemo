#pragma once

#include "pch.h"
#include "WinApp.h"

using namespace DirectX;

using Microsoft::WRL::ComPtr;

class GraphicsDemoApp
{
public:

	GraphicsDemoApp(UINT width, UINT height, std::wstring name);

	~GraphicsDemoApp();

public: // Lifecycle 함수

	/** 애플리케이션 시작 */
	void Init();

    /** 애플리케이션 상태 갱신, 비 렌더링 코드 호출. */
	void Update();

    /** 애플리케이션 렌더링, Update() 완료 후 호출됨. */
	void Render();

    /** 애플리케이션 종료, 자원 해제. */
	void Destroy();

    /** 입력이 들어올 때 */
    void OnKeyDown(UINT8 key);

    /** 입력 버튼이 떼졌을 때 */
    void OnKeyRelease(UINT8 key);

public: // Getters, Setters

    /** 너비 반환 */
    UINT GetWidth() const { return m_width; }
    
    /** 높이 반환 */
    UINT GetHeight() const { return m_height; }

    /** 창 제목 반환 */
    const WCHAR* GetTitle() const { return m_title.c_str(); }

    /**  */
    void SetCustomWindowText(LPCWSTR text);
    
    /** 에셋 절대경로 = > 상대경로 변환 */
    std::wstring GetAssetFullPath(LPCWSTR assetName);

private: // 그래픽스 Initializer, Helper

    /** 렌더링 초기화: GPU Device, Command Queue, Swap Chain, FrameBuffer 같은 Rendering Object들 생성 */
    void InitializeRenderingObjects();

    void LoadAssets();

    void PopulateCommandList();

    void WaitForPreviousFrame();

    void ParseCommandLineArgs(_In_reads_(argc) WCHAR* argv[], int argc);

    /**
     * Direct3D 12를 지원하는 하드웨어 어댑터를 가져온다. 지원하는 하드웨어가 없을 시, `ppAdapter`는 `nullptr`
     * 
     * @param requestHighPerformanceAdapter true일때 어댑터를 성능 순서로 정렬
     */
    void GetHardwareAdapter(
        _In_                      IDXGIFactory1*  pFactory,
        _Outptr_result_maybenull_ IDXGIAdapter1** ppAdapter,
                                  bool            requestHighPerformanceAdapter = false
    );

private:

    /** 뷰포트 너비 */
    UINT m_width;

    /** 뷰포트 높이 */
    UINT m_height;
    
    /** 뷰포트 종횡비 */
    float m_aspectRatio;

    /** Warp Device 사용여부 */
    bool m_useWarpDevice;

    /** 에셋 파일 루트 경로 */
    std::wstring m_assetsPath;

    /** 창 제목 */
    std::wstring m_title;

private:

    // Swap Chain에 사용되는 Back Buffer 개수
    static const UINT BackBufferCount = 2;

    // 파이프라인 객체
    CD3DX12_VIEWPORT m_viewport;
    CD3DX12_RECT     m_scissorRect;
    UINT             m_rtvDescriptorSize;
    
    ComPtr<IDXGISwapChain3>           m_swapChain;
    ComPtr<ID3D12Device>              m_device;
    ComPtr<ID3D12Resource>            m_renderTargets[BackBufferCount];
    ComPtr<ID3D12CommandAllocator>    m_commandAllocator;
    ComPtr<ID3D12CommandQueue>        m_commandQueue;
    ComPtr<ID3D12RootSignature>       m_rootSignature;
    ComPtr<ID3D12DescriptorHeap>      m_rtvHeap;
    ComPtr<ID3D12PipelineState>       m_pipelineState;
    ComPtr<ID3D12GraphicsCommandList> m_commandList;

    // 애플리케이션 자원
    ComPtr<ID3D12Resource>   m_vertexBuffer;
    D3D12_VERTEX_BUFFER_VIEW m_vertexBufferView;

    // 동기화 객체
    UINT                m_frameIndex;
    HANDLE              m_fenceEvent;
    ComPtr<ID3D12Fence> m_fence;
    UINT64              m_fenceValue;
};