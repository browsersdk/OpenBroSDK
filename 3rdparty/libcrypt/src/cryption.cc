#include <libcrypt.h>

#include <openssl/bio.h>
#include <openssl/evp.h>

#include <limits>
#include <string>
#include <utility>

namespace {

std::string BinaryToHex(const unsigned char *data, std::size_t size) {
  static constexpr char kHexDigits[] = "0123456789abcdef";
  std::string result;
  result.reserve(size * 2);
  for (std::size_t i = 0; i < size; ++i) {
    result.push_back(kHexDigits[data[i] >> 4]);
    result.push_back(kHexDigits[data[i] & 0x0f]);
  }
  return result;
}

} // namespace

bool Cryption::Base64Decode(const std::string &input, std::string &output) {
  if (input.empty() || input.size() > static_cast<std::size_t>(
                                          std::numeric_limits<int>::max())) {
    return false;
  }

  BIO *base64 = BIO_new(BIO_f_base64());
  if (!base64) {
    return false;
  }
  BIO_set_flags(base64, BIO_FLAGS_BASE64_NO_NL);

  BIO *memory = BIO_new_mem_buf(input.data(), static_cast<int>(input.size()));
  if (!memory) {
    BIO_free(base64);
    return false;
  }

  BIO *chain = BIO_push(base64, memory);
  if (!chain) {
    BIO_free(memory);
    BIO_free(base64);
    return false;
  }

  std::string decoded(input.size(), '\0');
  const int decoded_size =
      BIO_read(chain, decoded.data(), static_cast<int>(decoded.size()));
  BIO_free_all(chain);
  if (decoded_size <= 0) {
    return false;
  }

  decoded.resize(static_cast<std::size_t>(decoded_size));
  output = std::move(decoded);
  return true;
}

std::string Cryption::SHA256(const std::string &input, bool binary_to_hex) {
  if (input.empty()) {
    return {};
  }

  EVP_MD_CTX *context = EVP_MD_CTX_new();
  if (!context) {
    return {};
  }

  unsigned char digest[EVP_MAX_MD_SIZE] = {};
  unsigned int digest_size = 0;
  const bool succeeded =
      EVP_DigestInit_ex(context, EVP_sha256(), nullptr) == 1 &&
      EVP_DigestUpdate(context, input.data(), input.size()) == 1 &&
      EVP_DigestFinal_ex(context, digest, &digest_size) == 1;
  EVP_MD_CTX_free(context);
  if (!succeeded) {
    return {};
  }

  if (binary_to_hex) {
    return BinaryToHex(digest, digest_size);
  }
  return std::string(reinterpret_cast<const char *>(digest), digest_size);
}
