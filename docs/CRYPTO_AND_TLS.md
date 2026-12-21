# Cryptography, Hashing & TLS Sockets (`Crypto`, `RandomGenerator`, `SslSocket`)

Kite provides both **zero-dependency core randomness** (`RandomGenerator` AES-256-CTR CSPRNG) and **OpenSSL 3.x cryptography & TLS** (`Cipher`, `Hash`, `PublicKey`, `PrivateKey`, `SslSocket`) with RAII `SecureByteArray` memory wiping:

- **`Kite::Cipher`** (`#include <Kite/Crypto.h>`) — Authenticated symmetric encryption (**AES-256-GCM** and **ChaCha20-Poly1305**) with automatic 96-bit random nonces, 128-bit authentication tags, optional Additional Authenticated Data (AAD), and PBKDF2-HMAC-SHA256 key derivation.
- **`Kite::Hash` & `Kite::Crypto`** (`#include <Kite/Crypto.h>`) — One-shot and streaming `SHA-256` / `SHA-512` hashing, `HMAC-SHA256`, constant-time comparisons (`constantTimeEquals`), and CSPRNG `randomBytes`.
- **`Kite::PrivateKey` & `Kite::PublicKey`** (`#include <Kite/Crypto.h>`) — Asymmetric RSA ($\ge 2048$-bit), ECDSA (`P-256`/`P-384`), Ed25519 signatures, RSA-OAEP encryption, and X25519 ECDH shared-secret key exchange with encrypted PEM and DER serialization.
- **`Kite::RandomGenerator`** (`#include <Kite/RandomGenerator.h>`) — Pure C++20 AES-256-CTR cryptographically secure PRNG with runtime AES-NI hardware acceleration (~7.6 GiB/s) and OS entropy seeding (`getrandom` / `BCryptGenRandom` / `SecRandomCopyBytes`).
- **`Kite::SslSocket`** (`#include <Kite/Network.h>`) — OpenSSL TLS client and server sockets with SNI hostname verification, custom CA bundles, and cooperative `CancelToken` timeouts.

---

## 1. Authenticated Symmetric Encryption (`Kite::Cipher`)

`Cipher::encrypt` prepends a fresh 12-byte random nonce and appends a 16-byte authentication tag to the ciphertext (`nonce || ciphertext || tag`). `Cipher::decrypt` verifies the tag before returning plaintext and sets `*okOut = false` if the ciphertext, nonce, key, or AAD was tampered with:

```cpp
#include <Kite/Kite.h>

int main()
{
    // 1. Generate a random 256-bit key stored in RAII SecureByteArray (wiped on destruction)
    SecureByteArray key = Cipher::generateSecureKey();

    const ByteArray plaintext("{\"account\":\"PL61109010140000071219812874\",\"amount\":4200}");
    const ByteArray aad("tenant:eu-west-1:v1"); // Authenticated metadata (not encrypted)

    // 2. Encrypt with AES-256-GCM (or Cipher::ChaCha20Poly1305)
    ByteArray sealedBlob = Cipher::encrypt(plaintext.view(), key, Cipher::Aes256Gcm, aad.view());

    // 3. Decrypt and verify authenticity
    bool ok = false;
    SecureByteArray recovered = Cipher::decryptSecure(sealedBlob.view(), key, Cipher::Aes256Gcm, aad.view(), &ok);
    if (!ok)
    {
        eprintln("Authentication tag mismatch — data corrupted or tampered!");
        return 1;
    }

    println("Decrypted payload: {}", recovered.toByteArray().toString());
    return 0;
}
```

### Password-Based Key Derivation (PBKDF2-HMAC-SHA256)

```cpp
const ByteArray salt = Kite::Crypto::randomBytes(16);
SecureByteArray derivedKey = Cipher::deriveSecureKey("correct-horse-battery-staple", salt.view(), /*iterations=*/200000);

ByteArray encryptedVault = Cipher::encrypt(ByteArray("API_SECRET_TOKEN"), derivedKey);
```

---

## 2. Streaming Hashing, HMAC & Constant-Time Comparison

Use `Crypto::sha256` / `Crypto::sha512` for one-shot hashing, `Hash` for incremental chunked hashing of large files, and `Crypto::constantTimeEquals` when comparing MACs or tokens:

```cpp
#include <Kite/Kite.h>

int main()
{
    // 1. One-shot SHA-256 & HMAC-SHA256
    const String digestHex = Kite::Crypto::sha256("hello world").toHex();
    const ByteArray mac = Kite::Crypto::hmacSha256(ByteArray("webhook-secret"), ByteArray("{\"event\":\"paid\"}"));

    // Verify webhook signature in constant time
    const ByteArray receivedMac = ByteArray::fromHex(mac.toHex().toByteArrayView());
    if (!Kite::Crypto::constantTimeEquals(mac, receivedMac))
        return 1;

    // 2. Streaming SHA-256 over a large file without loading it into RAM
    Hash fileHasher(Hash::Sha256);
    File f("firmware.bin");
    if (f.open(File::ReadOnly))
    {
        while (true)
        {
            ByteArray chunk = f.read(64 * KB).toByteArray();
            if (chunk.isEmpty())
                break;
            fileHasher.update(chunk.view());
        }
        println("Firmware SHA-256: {}", fileHasher.final().toHex());
    }

    return 0;
}
```

---

## 3. Asymmetric Keys, Signatures & X25519 Key Exchange

`PrivateKey` and `PublicKey` support RSA ($\ge 2048$-bit), ECDSA (`P-256` / `P-384`), Ed25519 digital signatures, RSA-OAEP encryption, and X25519 Diffie-Hellman key agreement:

```cpp
#include <Kite/Kite.h>

int main()
{
    // 1. Generate an Ed25519 signing key pair and export encrypted PEM
    PrivateKey signingKey = PrivateKey::generateEd25519();
    PublicKey verifyKey = signingKey.toPublicKey();

    const String encryptedPem = signingKey.toPEM("private-key-passphrase");
    const ByteArray message("Release manifest v2.4.0");

    const ByteArray signature = signingKey.signMessage(message.view());
    const bool valid = verifyKey.verifyMessage(message.view(), signature.view());
    println("Ed25519 signature valid: {}", valid);

    // 2. RSA-2048 OAEP-SHA256 encryption
    PrivateKey rsaPriv = PrivateKey::generateRsa(2048);
    PublicKey rsaPub = rsaPriv.toPublicKey();

    const ByteArray wrappedSecret = rsaPub.encrypt(ByteArray("session-key-material"), Kite::EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256);
    const SecureByteArray unwrapped = rsaPriv.decryptSecure(wrappedSecret.view(), Kite::EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256);

    // 3. X25519 Elliptic-Curve Diffie-Hellman (ECDH) shared secret
    PrivateKey alicePriv = PrivateKey::generateX25519();
    PrivateKey bobPriv = PrivateKey::generateX25519();

    SecureByteArray aliceShared = alicePriv.deriveSecureSharedSecret(bobPriv.toPublicKey());
    SecureByteArray bobShared = bobPriv.deriveSecureSharedSecret(alicePriv.toPublicKey());
    println("ECDH secrets match: {}", Kite::Crypto::constantTimeEquals(aliceShared.toByteArray(), bobShared.toByteArray()));
    return 0;
}
```

---

## 4. High-Speed CSPRNG (`Kite::RandomGenerator`)

`RandomGenerator::global()` returns a pointer to a thread-safe AES-256-CTR CSPRNG seeded from OS entropy (with automatic fork-detection and re-seeding), requiring zero OpenSSL dependencies:

```cpp
#include <Kite/Core.h>

int main()
{
    auto* rng = RandomGenerator::global();

    const uint64 token64 = rng->generate64();
    const int diceRoll = rng->bounded(1, 7); // Uniform integer in [1, 6]
    ByteArray nonce(24, '\0');
    rng->fillBytes(nonce.data(), nonce.size());

    println("Token={:#x}, Roll={}, Nonce={}", token64, diceRoll, nonce.toHex());
    return 0;
}
```

---

## 5. TLS Client & Server Sockets (`Kite::SslSocket`)

`SslSocket` inherits from `TcpSocket` and adds OpenSSL TLS encryption, SNI hostname verification, custom CA certificate loading, and cooperative `CancelToken` cancellation:

```cpp
#include <Kite/Kite.h>

int main()
{
    SslSocket tls;
    tls.setPeerVerifyMode(SslSocket::VerifyPeer);
    tls.setServerName("example.com"); // TLS SNI + hostname certificate check
    tls.setCancelToken(CancelToken(Timeout{5000}));

    if (!tls.connectToHostEncrypted("example.com", 443))
    {
        eprintln("TLS handshake failed: {}", tls.errorString());
        return 1;
    }

    tls.write("GET / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n");
    if (tls.waitForReadyRead(3000))
    {
        ByteArray response = tls.readAll();
        println("Received {} encrypted bytes", response.size());
    }

    tls.disconnectFromHost();
    return 0;
}
```
