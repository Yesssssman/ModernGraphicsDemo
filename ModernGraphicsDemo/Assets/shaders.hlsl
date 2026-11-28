// 쉐이더 언어(.hlsl)로 작성된 쉐이더 스크립트. GPU를 제어하는 핵심 코드.

// Vertex shading 단계에서 Pixel Shading 단계로 데이터를 넘겨줄 때 데이터가 어떻게 넘어갈지 정의한 struct. DTO와 같은 개념.
struct PSInput
{
    float4 position : SV_POSITION; // SV(System Value). 화면상의 위치를 나타내는 .hlsl의 예약된 이름. (c++ 코드의 `public`, `class`와 같은 키워드라 이해하면 됨)
    float4 color    : COLOR;       // 스크립트에서 쓰지 않더라도 있어야 함. ("Pixel shader 파트" 주석 참조)
};

// ****************************************
// Vertex shader 파트
// ****************************************

// Input Layout 바인딩
PSInput VSMain(
    float4 position : POSITION, // D3D12_INPUT_ELEMENT_DESC에서 "POSITION"라고 명시
    float4 color    : COLOR     // D3D12_INPUT_ELEMENT_DESC에서 "COLOR"라고 명시
)
{
    PSInput result;

    result.position = position;
    result.color = color;

    return result;
}

// ****************************************
// Pixel shader 파트
// ****************************************

float4 PSMain(PSInput input) : SV_TARGET
{
    // 하나의 Pixel 컬러 반환
    return input.color;
}
