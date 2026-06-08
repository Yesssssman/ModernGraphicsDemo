#include "pch.h"
#include "GraphicsDemoApp.h"

_Use_decl_annotations_
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow)
{
    GraphicsDemoApp sample(1280, 720, L"GraphicsDemoApp");
    return WinApp::Run(&sample, hInstance, nCmdShow);
}