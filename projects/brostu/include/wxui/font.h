#pragma once

class wxWindow;

namespace brostu::FontManager {

bool Initialize();
void SetDefaultFaceName(std::string faceName);
wxFont DefaultFont();
void ApplyToWindow(wxWindow *window);

} // namespace brostu::FontManager
