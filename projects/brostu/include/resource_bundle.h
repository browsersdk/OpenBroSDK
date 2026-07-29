#if !defined(__BROSTU_RESOURCE_BUNDLE_H__)
#define __BROSTU_RESOURCE_BUNDLE_H__

class wxIcon;
class wxTopLevelWindow;

namespace brostu::ResourceBundle {

bool UseEmbeddedResources();
std::string ResourceRoot();

bool LoadBinary(const std::string &path, std::string *out);

bool LoadAppIcon(wxIcon *icon);
void ApplyAppIcon(wxTopLevelWindow *window);

} // namespace brostu::ResourceBundle

#endif ///__BROSTU_RESOURCE_BUNDLE_H__