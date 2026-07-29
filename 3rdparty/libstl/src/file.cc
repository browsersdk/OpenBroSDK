#include <libstl.hpp>
using namespace stl;

size_t Utils::FileSize(const path &input_pathname) {
  size_t result = 0;
  try {
    do {
      if (input_pathname.empty())
        break;
      if (!dispatch::path::Exists(input_pathname))
        break;
      result = static_cast<size_t>(dispatch::path::FileSize(input_pathname));
    } while (0);
  } catch (const dispatch::path::FilesystemError &e) {
    result = false;
    std::cout << e.what() << std::endl;
  }
  return result;
}
