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

#ifndef NKEYS_H_
#define NKEYS_H_

#include "natsp.h"
#include "crypto.h"

#define NKEYS_INVALID_ENCODED_KEY   "invalid encoded key"
#define NKEYS_INVALID_CHECKSUM      "invalid checksum"
#define NKEYS_INVALID_SEED          "invalid seed"
#define NKEYS_INVALID_PREFIX        "invalid prefix byte"
#define NKEYS_CURVE_SEED_CANNOT_SIGN "a curve seed cannot sign and has no signing public key"
#define NKEYS_ED25519_NO_CONTEXT    "an Ed25519 key cannot sign with a context"

// The context under which post-quantum keys sign the server nonce.
#define NKEYS_CLIENT_NONCE_CONTEXT  "NATS client auth nonce v1"

#define NKEYS_SEED_BYTES            32
#define NKEYS_PQ_PUBKEY_HDR         3

typedef enum
{
    natsKeyAlg_Ed25519 = 0,
    natsKeyAlg_X25519,
    natsKeyAlg_MLDSA44,
    natsKeyAlg_MLDSA65,
    natsKeyAlg_MLDSA87,
    natsKeyAlg_XWingMLDSA44,

} natsKeyAlg;

typedef struct
{
    natsKeyAlg      alg;
    char            role;   // 'O', 'A', 'U', 'N', 'C' or 'X' (curve)
    unsigned char   seed[NKEYS_SEED_BYTES];
    unsigned char   pubHdr[NKEYS_PQ_PUBKEY_HDR];    // The public key's header: 1 byte, or 3 for post-quantum
    int             pubHdrLen;

} natsKeySeed;

// The ML-DSA parameter set of `alg`, or 0 if it is not ML-DSA.
natsMLDSAParam
natsKeys_MLDSAParam(natsKeyAlg alg);

// Reports whether a string has a post-quantum seed header ('PQ' after the
// prefix and role). It checks only the header, not that the string is a seed.
bool
natsKeys_IsPQSeed(const char *encodedSeed);

// Decodes a classical or post-quantum seed string strictly: canonical base32,
// exact length, CRC and header. `encodedSeed` must be a non-NULL C string.
// Clear `seed` with natsCrypto_Clear after use.
natsStatus
natsKeys_DecodeSeed(const char *encodedSeed, natsKeySeed *seed);

// Signs `input` under `context` (NULL if `contextLen` is 0; empty for Ed25519).
// `sigMax` is the size of `sig`; NATS_CRYPTO_MAX_SIGN_BYTES always fits. If it
// is too small, returns NATS_INSUFFICIENT_BUFFER and sets `sigLen` to the size
// needed.
natsStatus
natsKeys_Sign(const char *encodedSeed,
              const unsigned char *context, int contextLen,
              const unsigned char *input, int inputLen,
              unsigned char *sig, int sigMax, int *sigLen);

// Same as natsKeys_Sign, into an allocated signature that the caller frees.
natsStatus
natsKeys_SignAlloc(const char *encodedSeed,
                   const unsigned char *context, int contextLen,
                   const unsigned char *input, int inputLen,
                   unsigned char **sig, int *sigLen);

// Derives the public key string of a seed that can sign, into an allocated
// string that the caller frees.
natsStatus
natsKeys_PublicKey(const char *encodedSeed, char **pubKey);

// Signs a server nonce, into an allocated signature that the caller frees.
// Post-quantum keys sign under NKEYS_CLIENT_NONCE_CONTEXT, Ed25519 keys with none.
natsStatus
natsKeys_SignNonce(const char *encodedSeed, const char *nonce, unsigned char **sig, int *sigLen);

#endif /* NKEYS_H_ */
