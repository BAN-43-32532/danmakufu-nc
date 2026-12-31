module;
#include <version>
#include <windows.h>

// Certificate declarations use Win32 types.
#include <wincrypt.h>
module dnc.engine.platform.http;
import std;

namespace engine::http {
// Mbed TLS consumes a PEM bundle. Read the Windows ROOT store for each HTTPS session.
auto system_ca_pem() -> std::optional<std::string> {
  auto store = CertOpenSystemStoreW(0, L"ROOT");
  if (!store) return std::string{};
  std::string    pem;
  PCCERT_CONTEXT cert{};
  while ((cert = CertEnumCertificatesInStore(store, cert))) {
    DWORD size{};
    if (
      !CryptBinaryToStringA(cert->pbCertEncoded, cert->cbCertEncoded, CRYPT_STRING_BASE64HEADER, nullptr, &size)
      || !size
    )
      continue;
    auto const offset = pem.size();
    pem.resize(offset + size);
    if (!CryptBinaryToStringA(
          cert->pbCertEncoded, cert->cbCertEncoded, CRYPT_STRING_BASE64HEADER, pem.data() + offset, &size
        ))
      size = 0;
    pem.resize(offset + size);
  }
  CertCloseStore(store, 0);
  return pem;
}
}  // namespace engine::http
