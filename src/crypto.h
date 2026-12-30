// Copyright 2019-2026 The NATS Authors
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#ifndef CRYPTO_H_
#define CRYPTO_H_

#include <stdbool.h>

#include "status.h"

#define NATS_CRYPTO_SECRET_BYTES    64
#define NATS_CRYPTO_SIGN_BYTES      64
#define NATS_CRYPTO_PUBLIC_BYTES    32

natsStatus
natsCrypto_Init(void);

natsStatus
natsCrypto_Sign(const unsigned char *seed,
                const unsigned char *input, int inputLen,
                unsigned char signature[NATS_CRYPTO_SIGN_BYTES]);

// Derives the Ed25519 public key from the seed.
natsStatus
natsCrypto_PublicKey(const unsigned char *seed,
                     unsigned char pubKey[NATS_CRYPTO_PUBLIC_BYTES]);

void
natsCrypto_Clear(void *mem, int memLen);

// ML-DSA (FIPS 204), for post-quantum nkeys. Without NATS_HAS_PQ_NKEYS, or
// with an OpenSSL that does not provide ML-DSA, natsCrypto_MLDSAPublicKey,
// _MLDSASign and _MLDSAVerify return NATS_ILLEGAL_STATE with
// NATS_CRYPTO_NO_PQ_SUPPORT_ERR once their arguments pass the checks.

#define NATS_CRYPTO_MLDSA_SEED_BYTES        32
#define NATS_CRYPTO_MLDSA_MAX_PUBKEY_BYTES  2592
#define NATS_CRYPTO_MLDSA_MAX_SIGN_BYTES    4627
#define NATS_CRYPTO_MAX_CONTEXT_BYTES       255

#define NATS_CRYPTO_NO_PQ_SUPPORT_ERR       "post-quantum nkeys require OpenSSL 3.5 or later, at build time (with TLS) and at run time"

typedef enum
{
    natsMLDSA_44 = 44,
    natsMLDSA_65 = 65,
    natsMLDSA_87 = 87,

} natsMLDSAParam;

// Size of a buffer that holds a signature of any key type.
#define NATS_CRYPTO_MAX_SIGN_BYTES          NATS_CRYPTO_MLDSA_MAX_SIGN_BYTES

// Checks a signature context: at most NATS_CRYPTO_MAX_CONTEXT_BYTES, and
// non-NULL if `contextLen` is not 0.
natsStatus
natsCrypto_CheckContext(const unsigned char *context, int contextLen);

// Returns true if ML-DSA is supported.
bool
natsCrypto_MLDSAAvailable(void);

// Size in bytes of a public key or signature, or 0 for an invalid `param`.
int
natsCrypto_MLDSAPublicKeyLen(natsMLDSAParam param);

int
natsCrypto_MLDSASignatureLen(natsMLDSAParam param);

// Derives the public key from the seed (FIPS 204 ML-DSA.KeyGen_internal).
// `pubKeyMax` is the size of `pubKey`, at least natsCrypto_MLDSAPublicKeyLen(param).
natsStatus
natsCrypto_MLDSAPublicKey(natsMLDSAParam param,
                          const unsigned char seed[NATS_CRYPTO_MLDSA_SEED_BYTES],
                          unsigned char *pubKey, int pubKeyMax, int *pubKeyLen);

// Signs `input` under `context` (NULL if `contextLen` is 0, at most
// NATS_CRYPTO_MAX_CONTEXT_BYTES). `sigMax` is the size of `sig`; if it is less
// than natsCrypto_MLDSASignatureLen(param), returns NATS_INSUFFICIENT_BUFFER and
// sets `sigLen` to the size needed. Signing is hedged unless `deterministic`
// is true, which is only for test vectors.
natsStatus
natsCrypto_MLDSASign(natsMLDSAParam param,
                     const unsigned char seed[NATS_CRYPTO_MLDSA_SEED_BYTES],
                     const unsigned char *context, int contextLen,
                     const unsigned char *input, int inputLen,
                     bool deterministic,
                     unsigned char *sig, int sigMax, int *sigLen);

// Sets `valid` to whether `sig` verifies; an invalid signature is not an error.
// Returns an error for an invalid `param`, public key size or context, or when
// ML-DSA is not supported.
natsStatus
natsCrypto_MLDSAVerify(natsMLDSAParam param,
                       const unsigned char *pubKey, int pubKeyLen,
                       const unsigned char *context, int contextLen,
                       const unsigned char *input, int inputLen,
                       const unsigned char *sig, int sigLen,
                       bool *valid);

#endif /* CRYPTO_H_ */
