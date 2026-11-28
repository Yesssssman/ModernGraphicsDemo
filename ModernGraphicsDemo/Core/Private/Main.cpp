#include "pch.h"
#include "GraphicsDemoApp.h"

_Use_decl_annotations_
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow)
{
    // 너비 1280, 높이 720의 "GraphicsDemoApp" 이라는 제목을 가진 Window 인스턴스 생성
    GraphicsDemoApp sample(1280, 720, L"GraphicsDemoApp");
    return WinApp::Run(&sample, hInstance, nCmdShow);
}