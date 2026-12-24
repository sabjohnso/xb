# WS-Security

xb implements [WS-Security 1.0](https://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-soap-message-security-1.0.pdf)
for SOAP message authentication. The implementation lives in the `xb::wss`
namespace, with cryptographic operations in `xb::wss::crypto`.

## Namespaces

| Prefix | Namespace |
|--------|-----------|
| `wsse` | `http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-secext-1.0.xsd` |
| `wsu` | `http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-utility-1.0.xsd` |

## Supported Token Types

### Username Token

The token defaults to PasswordDigest. The following example explicitly
selects PasswordText. Use it only over a protected connection. For a digest,
compute the password field as shown [below](#password-digest-authentication).

```cpp
#include <xb/wss.hpp>

xb::wss::username_token token;
token.username = "alice";
token.password = "secret";
token.password_type = xb::wss::password_text_type;
```

### X.509 Binary Security Token

For certificate-based authentication:

```cpp
xb::wss::binary_security_token bst;
bst.value_type = xb::wss::x509_token_type;
bst.encoding_type = xb::wss::base64_encoding_type;
bst.value = base64_encoded_cert;
```

### Timestamp

```cpp
xb::wss::timestamp ts;
ts.created = "2024-01-15T10:30:00Z";
ts.expires = "2024-01-15T10:35:00Z";  // optional
```

## Adding Security Headers

```cpp
#include <xb/wss_headers.hpp>

xb::soap::envelope env;
// ... build envelope ...

xb::wss::security_header security;
security.username = token;
security.ts = ts;

xb::wss::add_security_header(env, security);
```

## Extracting Security Headers

```cpp
#include <xb/wss_headers.hpp>

auto received =
    xb::wss::extract_security_header(env);

if (received.username) {
    std::cout << "User: " << received.username->username << "\n";
}
```

## Header Pipeline Integration

```cpp
#include <xb/wss_handler.hpp>

xb::soap::header_pipeline pipeline;
xb::wss::security_header wss_headers;

xb::wss::register_wss_handlers(pipeline, wss_headers);
pipeline.process(env);
```

## Cryptographic Operations

!!! note "Requires OpenSSL"
    Cryptographic functions require building xb with OpenSSL support.

```cpp
#include <xb/wss_crypto.hpp>

namespace crypto = xb::wss::crypto;

// Password digest (for PasswordDigest authentication)
std::string digest = crypto::compute_password_digest(
    nonce_base64, created_timestamp, password);

// Hash
auto sha256 = crypto::digest(
    crypto::hash_algorithm::sha256, data);

// HMAC
auto hmac = crypto::hmac(
    crypto::hash_algorithm::sha256, key, data);

// Random nonce
auto nonce = crypto::random_bytes(16);
```

### Password Digest Authentication

`compute_password_digest` defaults to SHA-256. It decodes the Base64 nonce
before hashing and returns the digest in Base64. For a peer that requires
the OASIS UsernameToken Profile 1.0 SHA-1 calculation, explicitly set
`token.digest_algorithm` to `crypto::hash_algorithm::sha1` before the call.

Use the current UTC timestamp for `created_timestamp` and supply the
password separately. The example uses the `crypto` alias above.

```cpp
#include <xb/xml_value.hpp>

xb::wss::username_token token;
token.username = "alice";
token.nonce = xb::format_base64_binary(crypto::random_bytes(16));
token.created = created_timestamp;
token.password = crypto::compute_password_digest(
    *token.nonce, *token.created, password, token.digest_algorithm);
```
