#ifndef LIBCRYPT_H_
#define LIBCRYPT_H_

#include <string>

class Cryption {
public:
  static bool Base64Decode(const std::string &input, std::string &output);
  static std::string SHA256(const std::string &input,
                            bool binary_to_hex = true);
};

#endif // LIBCRYPT_H_
