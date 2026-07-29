#include "brostu.h"

#include "res_embed_all.h"

#include <dispatch/path.hpp>
#include <libcrypt/include/libcrypt.h>
#include <wx/mstream.h>
#include <wx/toplevel.h>

#include <algorithm>
#include <iterator>

namespace brostu::ResourceBundle {
namespace {

std::string NormalizePath(std::string path) {
  std::replace(path.begin(), path.end(), '\\', '/');
  while (!path.empty() && path.front() == '/') {
    path.erase(path.begin());
  }
  while (path.rfind("./", 0) == 0) {
    path.erase(0, 2);
  }
  while (path.rfind("res/", 0) == 0) {
    path.erase(0, 4);
  }
  return path;
}

bool ReadFile(const std::string &path, std::string *out) {
  if (!out) return false;
  bool converted = false;
  const dispatch::path::Path nativePath =
      dispatch::path::FromUtf8(path, &converted);
  if (!converted) return false;
  std::ifstream file = dispatch::path::OpenInput(nativePath);
  if (!file) return false;
  out->assign(std::istreambuf_iterator<char>(file),
              std::istreambuf_iterator<char>());
  return true;
}

std::string JoinResourcePath(const std::string &path) {
  const std::string root = ResourceRoot();
  return root.empty() ? path : root + "/" + NormalizePath(path);
}

bool LoadEmbeddedResource(const std::string &path, std::string *out) {
  if (!out) return false;
  const std::string normalized = NormalizePath(path);
  const auto encoded =
      embedded_resources::Get("//brostu/res/" + normalized);
  if (encoded.empty()) {
    return false;
  }

  std::string decoded;
  if (!Cryption::Base64Decode(std::string(encoded), decoded)) {
    return false;
  }
  *out = std::move(decoded);
  return true;
}

} // namespace

bool UseEmbeddedResources() {
#if defined(BROSTU_USE_EMBEDDED_RESOURCES)
  return true;
#else
  return false;
#endif
}

std::string ResourceRoot() {
#if defined(BROSTU_SOURCE_RES_DIR)
  if (!UseEmbeddedResources()) {
    return BROSTU_SOURCE_RES_DIR;
  }
#endif
  return {};
}

bool LoadBinary(const std::string &path, std::string *out) {
  const std::string normalized = NormalizePath(path);

  if (!UseEmbeddedResources() && ReadFile(JoinResourcePath(normalized), out)) {
    return true;
  }
  if (LoadEmbeddedResource(normalized, out)) {
    return true;
  }
  return false;
}

bool LoadAppIcon(wxIcon *icon) {
  if (!icon) return false;

  std::string bytes;
  if (!LoadBinary("logo.ico", &bytes)) return false;

  wxMemoryInputStream stream(bytes.data(), bytes.size());
  wxImage image;
  if (!image.LoadFile(stream, wxBITMAP_TYPE_ICO)) return false;

  icon->CopyFromBitmap(wxBitmap(image));
  return icon->IsOk();
}

void ApplyAppIcon(wxTopLevelWindow *window) {
  if (!window) return;
  wxIcon icon;
  if (LoadAppIcon(&icon)) {
    window->SetIcon(icon);
  }
}

} // namespace brostu::ResourceBundle
