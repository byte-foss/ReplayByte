#pragma once
#include <filesystem>
#include <windows.h>
namespace ce::ui {
bool OpenMediaPopup(const std::filesystem::path& file,const std::filesystem::path& shots,bool image, HWND drawer = nullptr);
bool MediaPopupContains(POINT point);
bool MediaPopupOpen();
void CloseMediaPopup();
}
