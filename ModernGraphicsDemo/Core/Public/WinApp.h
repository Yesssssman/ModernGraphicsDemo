#pragma once

#include "pch.h"

class GraphicsDemoApp;

/**
 * 윈도우 창 실행을 돕는 Helper Class
 */
class WinApp
{
public:
	/**
	 * 윈도우 프로그램 시작
	 * 
	 * @param pGraphicsApp  프로그램 인스턴스
	 * 
	 * @param hInstance		애플리케이션 고유번호, 창 식별번호(HWND)와는 다름.
	 *						하나의 프로그램(HINSTANCE)은 여러 개의 창(HWND)을 가질수 있다.
	 * 
	 * @param nCmdShow		초기 창 모드
	 *						SW_SHOW		: 창 모드
	 *                      SW_MAXIMIZE : 전체화면
	 *                      SW_MINIMIZE : 최소화 (작업 표시줄에만 나타나고 화면에선 숨겨짐)
	 *                      SW_HIDE		: 백그라운드 (작업 표시줄에도 나타나지 않음)
	 */
	static int Run(GraphicsDemoApp* pGraphicsApp, HINSTANCE hInstance, int nCmdShow);

	/** HWND 반환 */
	static HWND GetHwnd() { return m_hwnd; }

protected:

	/**
	 * 윈도우 프로시져 콜백, Lifecycle 이벤트 발생 시마다 OS에 의해 호출됨.
	 * 
	 * e.g. 사용자가 마우스 왼쪽 버튼 누름 -> message가 `WM_KEYDOWN`인 프로시저 호출
	 *      OS가 화면을 렌더링함 -> message가 `WM_PAINT`인 프로시저 호출
	 */
	static LRESULT CALLBACK WindowProc(HWND hWnd, UINT pMessage, WPARAM wParam, LPARAM lParam);

private:

	/** Windows OS에서 사용되는 창 식별번호 */
	static HWND m_hwnd;

};