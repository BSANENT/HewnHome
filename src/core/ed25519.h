#pragma once

#include <QByteArray>

namespace hewn::ed25519 {

// Checks an Ed25519 signature (RFC 8032). Verify only: HewnHome never signs,
// the private key stays with whoever hands out trial codes.
// publicKey is 32 bytes, signature 64 bytes.
bool verify(const QByteArray &publicKey, const QByteArray &message, const QByteArray &signature);

} // namespace hewn::ed25519
